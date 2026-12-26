#pragma once

namespace ailo {

class App;

// The demo scene: Sponza + animated character, and an ImGui console.
// Requires: AssetPlugin, RenderPlugin, ImGuiPlugin, AnimationPlugin, added before it.
// Optional: OrbitCameraPlugin, to move the camera; PhysicsPlugin, added before it, for the falling cubes.
// Stages:   Startup, Update.
struct SandboxPlugin {
    void build(App& app);
};

}
