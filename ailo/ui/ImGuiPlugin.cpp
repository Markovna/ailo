#include "ImGuiPlugin.h"

#include <cfloat>
#include <optional>

#include <imgui.h>

#include "UiLayer.h"
#include "app/App.h"
#include "input/InputSystem.h"
#include "platform/PlatformPlugin.h"
#include "render/ImGuiRenderer.h"

namespace ailo {

namespace {

// The touch that drives ImGui's mouse: the first finger that goes down while no other one does.
struct ImGuiTouch {
    std::optional<uint32_t> id;
};

void subscribeTouch(InputSystem& input, ImGuiTouch& touch) {
    input.subscribe<TouchPressedEvent>([&touch](const TouchPressedEvent& e) {
        if (touch.id) {
            return;
        }
        touch.id = e.id;
        ImGuiIO& io = ImGui::GetIO();
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(static_cast<float>(e.x), static_cast<float>(e.y));
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    });

    input.subscribe<TouchMovedEvent>([&touch](const TouchMovedEvent& e) {
        if (touch.id != e.id) {
            return;
        }
        ImGuiIO& io = ImGui::GetIO();
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(static_cast<float>(e.x), static_cast<float>(e.y));
    });

    input.subscribe<TouchReleasedEvent>([&touch](const TouchReleasedEvent& e) {
        if (touch.id != e.id) {
            return;
        }
        touch.id.reset();
        ImGuiIO& io = ImGui::GetIO();
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        // A canceled touch is released away from everything, so it doesn't click what it was on.
        if (!e.canceled) {
            io.AddMousePosEvent(static_cast<float>(e.x), static_cast<float>(e.y));
        }
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        // A finger doesn't hover once lifted: without this the last touched widget stays hovered.
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    });
}

void subscribeInput(InputSystem& input) {
    input.subscribe<KeyPressedEvent>([](const KeyPressedEvent& e) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, (e.modifiers & ModifierKey::Control) != ModifierKey::None);
        io.AddKeyEvent(ImGuiMod_Shift, (e.modifiers & ModifierKey::Shift) != ModifierKey::None);
        io.AddKeyEvent(ImGuiMod_Alt, (e.modifiers & ModifierKey::Alt) != ModifierKey::None);
        io.AddKeyEvent(ImGuiMod_Super, (e.modifiers & ModifierKey::Super) != ModifierKey::None);
        //TODO: map ailo keys to imgui keys
    });

    input.subscribe<MouseButtonPressedEvent>([](const MouseButtonPressedEvent& e) {
        ImGui::GetIO().AddMouseButtonEvent(static_cast<int>(e.button), true);
    });

    input.subscribe<MouseButtonReleasedEvent>([](const MouseButtonReleasedEvent& e) {
        ImGui::GetIO().AddMouseButtonEvent(static_cast<int>(e.button), false);
    });

    input.subscribe<MouseMovedEvent>([](const MouseMovedEvent& e) {
        ImGui::GetIO().AddMousePosEvent(static_cast<float>(e.x), static_cast<float>(e.y));
    });

    input.subscribe<MouseScrolledEvent>([](const MouseScrolledEvent& e) {
        ImGui::GetIO().AddMouseWheelEvent(static_cast<float>(e.xOffset), static_cast<float>(e.yOffset));
    });
}

class ImGuiLayer final : public UiLayer {
public:
    ImGuiLayer(ImGuiRenderer& renderer, const Window& window, InputCapture& capture)
        : m_renderer(renderer), m_window(window), m_capture(capture) {}

    void beginFrame(float dt) override {
        ImGuiIO& io = ImGui::GetIO();
        io.DeltaTime = dt > 0.0f ? dt : 1.0f / 60.0f;

        auto size = m_window.size();
        auto fbSize = m_window.framebufferSize();
        io.DisplaySize = ImVec2(static_cast<float>(size.width), static_cast<float>(size.height));
        io.DisplayFramebufferScale = ImVec2(
            size.width > 0 ? static_cast<float>(fbSize.width) / static_cast<float>(size.width) : 1.0f,
            size.height > 0 ? static_cast<float>(fbSize.height) / static_cast<float>(size.height) : 1.0f);

        ImGui::NewFrame();

        m_capture.mouse = io.WantCaptureMouse;
        m_capture.keyboard = io.WantCaptureKeyboard;
    }

    void render(const RenderTargetHandle& target) override {
        ImGui::Render();
        m_renderer.processImGuiCommands(ImGui::GetDrawData(), ImGui::GetIO(), target);
    }

    // NewFrame asserts that the previous frame was ended. render() ends it via ImGui::Render(), but it isn't called
    // when the frame is skipped. EndFrame() is a no-op if the frame already ended.
    void endFrame() override { ImGui::EndFrame(); }

private:
    ImGuiRenderer& m_renderer;
    const Window& m_window;
    InputCapture& m_capture;
};

}

void ImGuiPlugin::build(App& app) {
    // Inserted after the RenderAPI, so the World destroys it before the device, after RenderPlugin's
    // shutdown has waited for the GPU.
    auto& imgui = app.insertResource<ImGuiRenderer>(&app.resource<RenderAPI>());

    subscribeInput(app.resource<InputSystem>());
    subscribeTouch(app.resource<InputSystem>(), app.insertResource<ImGuiTouch>());

    app.insertResourceAs<UiLayer, ImGuiLayer>(imgui, app.resource<Window>(), app.resource<InputCapture>());
}

}
