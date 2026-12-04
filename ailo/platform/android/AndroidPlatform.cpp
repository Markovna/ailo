#include "platform/Platform.h"

#include <chrono>
#include <stdexcept>

#include <android/native_window.h>
#include <android_native_app_glue.h>

#include "app/Main.h"
#include "input/InputSystem.h"

namespace ailo {

struct Platform::Impl {
    android_app* app = nullptr;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    bool paused = true;
    std::function<void()> surfaceCreated;
    std::function<void()> surfaceLost;
    InputSystem* input = nullptr;

    void pollEvents(int timeoutMillis) {
        while (!app->destroyRequested) {
            android_poll_source* source = nullptr;
            const int id = ALooper_pollOnce(timeoutMillis, nullptr, nullptr, reinterpret_cast<void**>(&source));
            if (id < 0 && id != ALOOPER_POLL_CALLBACK) {
                break;
            }
            if (source) {
                source->process(app, source);
            }
            // Only the first poll waits; the rest drains what is already queued.
            timeoutMillis = 0;
        }
    }

    // Mouse and stylus motion arrive here too; only touchscreen pointers become touches.
    bool onInput(const AInputEvent* event) {
        if (!input || AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION ||
            (AInputEvent_getSource(event) & AINPUT_SOURCE_TOUCHSCREEN) != AINPUT_SOURCE_TOUCHSCREEN) {
            return false;
        }

        const int32_t action = AMotionEvent_getAction(event);
        const auto actionIndex = static_cast<size_t>(
            (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        auto id = [&](size_t i) { return static_cast<uint32_t>(AMotionEvent_getPointerId(event, i)); };
        auto x = [&](size_t i) { return static_cast<double>(AMotionEvent_getX(event, i)); };
        auto y = [&](size_t i) { return static_cast<double>(AMotionEvent_getY(event, i)); };
        const size_t count = AMotionEvent_getPointerCount(event);

        switch (action & AMOTION_EVENT_ACTION_MASK) {
            case AMOTION_EVENT_ACTION_DOWN:
            case AMOTION_EVENT_ACTION_POINTER_DOWN:
                input->pushEvent(TouchPressedEvent { .id = id(actionIndex), .x = x(actionIndex), .y = y(actionIndex) });
                break;
            case AMOTION_EVENT_ACTION_MOVE:
                // One event carries every pointer that is down.
                for (size_t i = 0; i < count; i++) {
                    input->pushEvent(TouchMovedEvent { .id = id(i), .x = x(i), .y = y(i) });
                }
                break;
            case AMOTION_EVENT_ACTION_UP:
            case AMOTION_EVENT_ACTION_POINTER_UP:
                input->pushEvent(TouchReleasedEvent { .id = id(actionIndex), .x = x(actionIndex), .y = y(actionIndex) });
                break;
            case AMOTION_EVENT_ACTION_CANCEL:
                for (size_t i = 0; i < count; i++) {
                    input->pushEvent(TouchReleasedEvent { .id = id(i), .x = x(i), .y = y(i), .canceled = true });
                }
                break;
            default:
                return false;
        }
        return true;
    }

    void onCommand(int32_t command) {
        switch (command) {
            // The glue sets app->window before this runs.
            case APP_CMD_INIT_WINDOW:
                if (surfaceCreated) {
                    surfaceCreated();
                }
                break;
            case APP_CMD_TERM_WINDOW:
                if (surfaceLost) {
                    surfaceLost();
                }
                break;
            case APP_CMD_RESUME:
                paused = false;
                break;
            case APP_CMD_PAUSE:
                paused = true;
                break;
            default:
                break;
        }
    }
};

Platform::Platform() : m_impl(std::make_unique<Impl>()) {
    m_impl->app = androidApp();
    if (!m_impl->app) {
        throw std::runtime_error("The Android platform needs the app that android_main was started with");
    }
    m_impl->app->userData = m_impl.get();
    m_impl->app->onAppCmd = [](android_app* app, int32_t command) {
        static_cast<Impl*>(app->userData)->onCommand(command);
    };
    m_impl->app->onInputEvent = [](android_app* app, AInputEvent* event) -> int32_t {
        return static_cast<Impl*>(app->userData)->onInput(event) ? 1 : 0;
    };
}

Platform::~Platform() {
    m_impl->app->onAppCmd = nullptr;
    m_impl->app->onInputEvent = nullptr;
    m_impl->app->userData = nullptr;
}

// The window exists before the game asks for it, and its size is the screen's: desc is ignored.
Platform::WindowHandle Platform::createWindow(const WindowDesc&) {
    return m_impl.get();
}

void Platform::destroyWindow(WindowHandle) {
    m_impl->surfaceCreated = nullptr;
    m_impl->surfaceLost = nullptr;
}

bool Platform::shouldClose(WindowHandle) const {
    return m_impl->app->destroyRequested != 0;
}

Extent Platform::windowSize(WindowHandle handle) const {
    return framebufferSize(handle);
}

Extent Platform::framebufferSize(WindowHandle) const {
    ANativeWindow* window = m_impl->app->window;
    if (!window) {
        return {};
    }
    return { ANativeWindow_getWidth(window), ANativeWindow_getHeight(window) };
}

NativeWindow Platform::nativeWindow(WindowHandle) const {
    return { .window = m_impl->app->window };
}

bool Platform::hasSurface(WindowHandle) const {
    return m_impl->app->window != nullptr;
}

bool Platform::isSuspended(WindowHandle) const {
    return m_impl->paused;
}

void Platform::setSurfaceCreatedCallback(WindowHandle, std::function<void()> callback) {
    m_impl->surfaceCreated = std::move(callback);
}

void Platform::setSurfaceLostCallback(WindowHandle, std::function<void()> callback) {
    m_impl->surfaceLost = std::move(callback);
}

void Platform::setCursorCaptured(WindowHandle, bool) {
}

void Platform::pumpEvents(InputSystem& input) {
    m_impl->input = &input;
    m_impl->pollEvents(0);
}

void Platform::waitEvents(InputSystem& input) {
    m_impl->input = &input;
    m_impl->pollEvents(-1);
}

double Platform::time() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_impl->start).count();
}

}
