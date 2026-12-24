#pragma once

#include <concepts>
#include <format>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
#include <entt/entt.hpp>

#include "ecs/Scene.h"

namespace ailo {

// Owns the scene and all engine-wide resources (singletons such as RenderAPI, Renderer, AssetServer).
// Resources are heap-allocated, so references stay valid when more resources are inserted,
// and they are destroyed in reverse insertion order after the scene has been cleared.
class World {
public:
    World() = default;
    ~World();

    World(const World&) = delete;
    World& operator=(const World&) = delete;

    Scene& scene() { return m_scene; }
    const Scene& scene() const { return m_scene; }

    template<typename T, typename... Args>
    T& insertResource(Args&&... args) {
        return insertAs<T, T>(std::forward<Args>(args)...);
    }

    // Deduces the resource type from the value: insertResource(Tick { .current = 0 }).
    // Both template arguments are spelled out so this can only call the overload above.
    template<typename T>
    std::remove_cvref_t<T>& insertResource(T&& value) {
        return insertResource<std::remove_cvref_t<T>, T>(std::forward<T>(value));
    }

    // Constructs a D that is found as B only: resource<D>() doesn't see it.
    template<typename B, typename D, typename... Args>
        requires std::derived_from<D, B>
    D& insertResourceAs(Args&&... args) {
        return insertAs<B, D>(std::forward<Args>(args)...);
    }

    template<typename T>
    T* tryResource() {
        auto it = m_index.find(entt::type_hash<T>::value());
        return it != m_index.end() ? static_cast<T*>(it->second) : nullptr;
    }

    template<typename T>
    const T* tryResource() const {
        return const_cast<World*>(this)->tryResource<T>();
    }

    template<typename T>
    T& resource() {
        if (auto* ptr = tryResource<T>()) {
            return *ptr;
        }
        throw std::runtime_error(std::format("missing resource: {}", entt::type_name<T>::value()));
    }

    template<typename T>
    const T& resource() const {
        return const_cast<World*>(this)->resource<T>();
    }

    template<typename T>
    bool hasResource() const {
        return m_index.contains(entt::type_hash<T>::value());
    }

private:
    struct HolderBase {
        virtual ~HolderBase() = default;
    };

    template<typename T>
    struct Holder final : HolderBase {
        template<typename... Args>
        explicit Holder(Args&&... args) : value(std::forward<Args>(args)...) {}
        T value;
    };

    template<typename B, typename D, typename... Args>
    D& insertAs(Args&&... args) {
        const auto id = entt::type_hash<B>::value();
        if (m_index.contains(id)) {
            throw std::runtime_error(std::format("resource already inserted: {}", entt::type_name<B>::value()));
        }

        auto holder = std::make_unique<Holder<D>>(std::forward<Args>(args)...);
        D& ref = holder->value;
        m_resources.push_back(std::move(holder));
        m_index[id] = static_cast<B*>(&ref);
        return ref;
    }

    Scene m_scene;
    std::vector<std::unique_ptr<HolderBase>> m_resources;
    // Each pointer was converted to the type it is registered as, which may not be at offset 0 of the resource.
    entt::dense_map<entt::id_type, void*> m_index;
};

inline World::~World() {
    // Entities first: components hold AssetPtrs and GPU handles owned by resources.
    m_scene.clear();

    while (!m_resources.empty()) {
        m_resources.pop_back();
    }
}

}
