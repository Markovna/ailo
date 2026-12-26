#pragma once

#include "Application.h"

namespace ailo {

class AnimationSystem;
class App;
class CameraController;
class EventLoop;
class PhysicsSimulation;
class SceneRenderer;
class Simulation;
class UiLayer;
struct FixedTime;
struct Time;

class DefaultApplication final : public Application {
public:
    // The pointers are optional.
    DefaultApplication(EventLoop& events, SceneRenderer& renderer, Simulation& simulation,
                       Time& time, FixedTime& fixed,
                       PhysicsSimulation* physics, AnimationSystem* animation,
                       CameraController* camera, UiLayer* ui);

    void start() override;
    bool tick() override;
    void stop() override;

private:
    EventLoop& m_events;
    SceneRenderer& m_renderer;
    Simulation& m_simulation;
    Time& m_time;
    FixedTime& m_fixed;
    PhysicsSimulation* m_physics;
    AnimationSystem* m_animation;
    CameraController* m_camera;
    UiLayer* m_ui;
};

// Requires: EventLoop, SceneRenderer, Time.
// Optional: PhysicsSimulation, AnimationSystem, CameraController, UiLayer.
// Systems can be added to the Simulation before or after it.
struct DefaultApplicationPlugin {
    void build(App& app);
};

}
