#include "PlatformPlugin.h"

#include "EventLoop.h"
#include "app/App.h"
#include "input/InputSystem.h"

namespace ailo {

Window::Window(Platform& platform, const WindowDesc& desc)
    : m_platform(platform),
      m_handle(platform.createWindow(desc)) {
    platform.setSurfaceCreatedCallback(m_handle, [this] {
        for (auto& listener : m_surfaceCreatedListeners) {
            listener();
        }
    });
    platform.setSurfaceLostCallback(m_handle, [this] {
        for (auto& listener : m_surfaceLostListeners) {
            listener();
        }
    });
}

Window::~Window() {
    m_platform.destroyWindow(m_handle);
}

bool Window::shouldClose() const {
    return m_platform.shouldClose(m_handle);
}

Extent Window::size() const {
    return m_platform.windowSize(m_handle);
}

Extent Window::framebufferSize() const {
    return m_platform.framebufferSize(m_handle);
}

float Window::aspect() const {
    auto [width, height] = framebufferSize();
    return height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 0.0f;
}

NativeWindow Window::nativeWindow() const {
    return m_platform.nativeWindow(m_handle);
}

bool Window::isRenderable() const {
    const auto [width, height] = framebufferSize();
    return width > 0 && height > 0 && m_platform.hasSurface(m_handle) && !m_platform.isSuspended(m_handle);
}

void Window::onSurfaceCreated(std::function<void()> listener) {
    if (m_platform.hasSurface(m_handle)) {
        listener();
    }
    m_surfaceCreatedListeners.push_back(std::move(listener));
}

void Window::onSurfaceLost(std::function<void()> listener) {
    m_surfaceLostListeners.push_back(std::move(listener));
}

namespace {

class WindowEventLoop final : public EventLoop {
public:
    WindowEventLoop(Platform& platform, const Window& window, InputSystem& input)
        : m_platform(platform), m_window(window), m_input(input) {}

    void pump() override { m_platform.pumpEvents(m_input); }
    void wait() override { m_platform.waitEvents(m_input); }
    void processInput() override { m_input.processEvents(); }

    bool canRender() const override { return m_window.isRenderable(); }
    bool shouldClose() const override { return m_window.shouldClose(); }
    double now() const override { return m_platform.time(); }

private:
    Platform& m_platform;
    const Window& m_window;
    InputSystem& m_input;
};

}

void PlatformPlugin::build(App& app) {
    auto& platform = app.insertResource<Platform>();
    auto& appWindow = app.insertResource<Window>(platform, window);
    auto& input = app.insertResource<InputSystem>();
    app.insertResource<InputCapture>();
    app.insertResource<Time>(Time { .realElapsed = platform.time() });
    app.insertResourceAs<EventLoop, WindowEventLoop>(platform, appWindow, input);
}

}
