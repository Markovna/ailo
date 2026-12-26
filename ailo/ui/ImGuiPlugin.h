#pragma once

namespace ailo {

class App;

// Requires: PlatformPlugin, RenderPlugin.
// Resources: ImGuiRenderer (owns the ImGui context and its GPU objects), UiLayer.
// Input:     forwards mouse buttons, position, wheel and key modifiers from InputSystem to ImGui. The first finger
//            down acts as the left mouse button.
// Render:    ImGui::Render + draw, as a Renderer overlay pass.
// UiLayer::beginFrame: starts the ImGui frame, updates InputCapture.
// UiLayer::endFrame: ends the ImGui frame if the renderer skipped it (e.g. swapchain out of date).
struct ImGuiPlugin {
    void build(App& app);
};

}
