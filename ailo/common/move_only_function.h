#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace ailo {

template<typename Signature>
class move_only_function;

namespace detail {

template<typename T>
struct is_move_only_function : std::false_type {};

template<typename Signature>
struct is_move_only_function<move_only_function<Signature>> : std::true_type {};

// std::move_only_function, which Android's libc++ doesn't have, for the signatures R(Args...) [const] [noexcept].
// Callables that fit in kInlineSize and can be moved without throwing are stored inline, others on the heap. Calling
// an empty function is undefined.
template<bool Const, bool Noexcept, typename R, typename... Args>
class move_only_function_base {
    // The callable as the signature's qualifiers let it be called.
    template<typename T>
    using callable_ref = std::conditional_t<Const, const T&, T&>;

    template<typename T>
    static constexpr bool is_callable_from = Noexcept ? std::is_nothrow_invocable_r_v<R, callable_ref<T>, Args...>
                                                      : std::is_invocable_r_v<R, callable_ref<T>, Args...>;

public:
    move_only_function_base() noexcept = default;
    move_only_function_base(std::nullptr_t) noexcept {}

    template<typename F>
        requires (!std::is_same_v<std::remove_cvref_t<F>, move_only_function_base> &&
                  !is_move_only_function<std::remove_cvref_t<F>>::value && is_callable_from<std::decay_t<F>>)
    move_only_function_base(F&& f) {
        using T = std::decay_t<F>;
        if constexpr (std::is_pointer_v<T> || std::is_member_pointer_v<T>) {
            if (f == nullptr) {
                return;
            }
        }

        if constexpr (kStoredInline<T>) {
            ::new (static_cast<void*>(m_storage)) T(std::forward<F>(f));
            m_ops = &kInlineOps<T>;
        } else {
            *reinterpret_cast<T**>(m_storage) = new T(std::forward<F>(f));
            m_ops = &kHeapOps<T>;
        }
    }

    move_only_function_base(move_only_function_base&& other) noexcept {
        takeFrom(other);
    }

    move_only_function_base& operator=(move_only_function_base&& other) noexcept {
        if (this != &other) {
            reset();
            takeFrom(other);
        }
        return *this;
    }

    move_only_function_base& operator=(std::nullptr_t) noexcept {
        reset();
        return *this;
    }

    move_only_function_base(const move_only_function_base&) = delete;
    move_only_function_base& operator=(const move_only_function_base&) = delete;

    ~move_only_function_base() {
        reset();
    }

    explicit operator bool() const noexcept { return m_ops != nullptr; }

    R operator()(Args... args) noexcept(Noexcept) requires (!Const) {
        return m_ops->invoke(m_storage, std::forward<Args>(args)...);
    }

    // The invokers only call the callable as const.
    R operator()(Args... args) const noexcept(Noexcept) requires Const {
        return m_ops->invoke(const_cast<unsigned char*>(m_storage), std::forward<Args>(args)...);
    }

    void swap(move_only_function_base& other) noexcept {
        move_only_function_base temp = std::move(other);
        other = std::move(*this);
        *this = std::move(temp);
    }

    friend bool operator==(const move_only_function_base& f, std::nullptr_t) noexcept { return !f; }

private:
    static constexpr size_t kInlineSize = 3 * sizeof(void*);

    template<typename T>
    static constexpr bool kStoredInline = sizeof(T) <= kInlineSize && alignof(T) <= alignof(std::max_align_t) &&
                                          std::is_nothrow_move_constructible_v<T>;

    struct Ops {
        R (*invoke)(void* storage, Args&&... args) noexcept(Noexcept);
        // Moves the callable from one storage into the other, leaving `from` empty.
        void (*move)(void* from, void* to) noexcept;
        void (*destroy)(void* storage) noexcept;
    };

    template<typename T>
    static R invoke(callable_ref<T> callable, Args&&... args) noexcept(Noexcept) {
        if constexpr (std::is_void_v<R>) {
            std::invoke(callable, std::forward<Args>(args)...);
        } else {
            return std::invoke(callable, std::forward<Args>(args)...);
        }
    }

    template<typename T>
    static constexpr Ops kInlineOps = {
        [](void* storage, Args&&... args) noexcept(Noexcept) -> R {
            return invoke<T>(*static_cast<T*>(storage), std::forward<Args>(args)...);
        },
        [](void* from, void* to) noexcept {
            ::new (to) T(std::move(*static_cast<T*>(from)));
            std::destroy_at(static_cast<T*>(from));
        },
        [](void* storage) noexcept {
            std::destroy_at(static_cast<T*>(storage));
        },
    };

    template<typename T>
    static constexpr Ops kHeapOps = {
        [](void* storage, Args&&... args) noexcept(Noexcept) -> R {
            return invoke<T>(**static_cast<T**>(storage), std::forward<Args>(args)...);
        },
        [](void* from, void* to) noexcept {
            *static_cast<T**>(to) = *static_cast<T**>(from);
        },
        [](void* storage) noexcept {
            delete *static_cast<T**>(storage);
        },
    };

    void takeFrom(move_only_function_base& other) noexcept {
        if (other.m_ops) {
            other.m_ops->move(other.m_storage, m_storage);
            m_ops = std::exchange(other.m_ops, nullptr);
        }
    }

    void reset() noexcept {
        if (m_ops) {
            m_ops->destroy(m_storage);
            m_ops = nullptr;
        }
    }

    alignas(std::max_align_t) unsigned char m_storage[kInlineSize];
    const Ops* m_ops = nullptr;
};

}

template<typename R, typename... Args>
class move_only_function<R(Args...)> : public detail::move_only_function_base<false, false, R, Args...> {
    using detail::move_only_function_base<false, false, R, Args...>::move_only_function_base;
};

template<typename R, typename... Args>
class move_only_function<R(Args...) const> : public detail::move_only_function_base<true, false, R, Args...> {
    using detail::move_only_function_base<true, false, R, Args...>::move_only_function_base;
};

template<typename R, typename... Args>
class move_only_function<R(Args...) noexcept> : public detail::move_only_function_base<false, true, R, Args...> {
    using detail::move_only_function_base<false, true, R, Args...>::move_only_function_base;
};

template<typename R, typename... Args>
class move_only_function<R(Args...) const noexcept> : public detail::move_only_function_base<true, true, R, Args...> {
    using detail::move_only_function_base<true, true, R, Args...>::move_only_function_base;
};

template<typename Signature>
void swap(move_only_function<Signature>& a, move_only_function<Signature>& b) noexcept {
    a.swap(b);
}

}
