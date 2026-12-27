#pragma once

#include "Application.h"

namespace ailo {

class AnimationSystem;
class App;
class EventLoop;
class PhysicsSimulation;
class RenderAPI;
class SceneRenderer;
class Simulation;
class UiLayer;
struct FixedTime;
struct Time;
struct WindowSwapChain;

class DefaultApplication final : public Application {
public:
    // The pointers are optional.
    DefaultApplication(EventLoop& events, RenderAPI& renderAPI, const WindowSwapChain& window,
                       SceneRenderer& renderer, Simulation& simulation,
                       Time& time, FixedTime& fixed,
                       PhysicsSimulation* physics, AnimationSystem* animation,
                       UiLayer* ui);

    void start() override;
    bool tick() override;
    void stop() override;

private:
    EventLoop& m_events;
    RenderAPI& m_renderAPI;
    const WindowSwapChain& m_window;
    SceneRenderer& m_renderer;
    Simulation& m_simulation;
    Time& m_time;
    FixedTime& m_fixed;
    PhysicsSimulation* m_physics;
    AnimationSystem* m_animation;
    UiLayer* m_ui;
};

// Requires: EventLoop, RenderAPI, WindowSwapChain, SceneRenderer, Time.
// Optional: PhysicsSimulation, AnimationSystem, UiLayer.
// Systems can be added to the Simulation before or after it.
struct DefaultApplicationPlugin {
    void build(App& app);
};

}
