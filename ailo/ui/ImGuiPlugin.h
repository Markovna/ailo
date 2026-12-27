#pragma once

namespace ailo {

class App;

// Requires: PlatformPlugin, RenderAPI (inserted by RenderPlugin).
// Resources: ImGuiRenderer (owns the ImGui context and its GPU objects), UiLayer.
// Input:     forwards mouse buttons, position, wheel and key modifiers from InputSystem to ImGui. The first finger
//            down acts as the left mouse button.
// UiLayer::beginFrame: starts the ImGui frame, updates InputCapture.
// UiLayer::render: ImGui::Render, then draws over the given target.
// UiLayer::endFrame: ends the ImGui frame if it wasn't rendered (e.g. swapchain out of date).
struct ImGuiPlugin {
    void build(App& app);
};

}
