#include "DefaultApplication.h"

#include "App.h"
#include "Simulation.h"
#include "Time.h"
#include "ecs/AnimationSystem.h"
#include "ecs/CameraController.h"
#include "physics/PhysicsSimulation.h"
#include "platform/EventLoop.h"
#include "render/SceneRenderer.h"
#include "ui/UiLayer.h"
#include "utils/Tracing.h"

namespace ailo {

DefaultApplication::DefaultApplication(EventLoop& events, SceneRenderer& renderer, Simulation& simulation,
                                       Time& time, FixedTime& fixed,
                                       PhysicsSimulation* physics, AnimationSystem* animation,
                                       CameraController* camera, UiLayer* ui)
    : m_events(events), m_renderer(renderer), m_simulation(simulation),
      m_time(time), m_fixed(fixed),
      m_physics(physics), m_animation(animation),
      m_camera(camera), m_ui(ui) {}

void DefaultApplication::start() {
    m_simulation.run(Stage::Startup);
}

bool DefaultApplication::tick() {
    AILO_TRACING(AILO_TRACING_CATEGORY_APP);

    m_events.pump();
    while (!m_events.canRender() && !m_events.shouldClose()) {
        m_events.wait();
    }
    if (m_events.shouldClose()) {
        return false;
    }
    advanceTime(m_time, m_fixed, m_events.now());

    m_events.processInput();
    if (m_ui) m_ui->beginFrame(m_time.realDelta);
    if (m_camera) m_camera->update(m_time.delta);
    m_simulation.run(Stage::Update);

    m_fixed.forEachStep([&] {
        if (m_physics) m_physics->step(m_fixed.step);
        m_simulation.run(Stage::FixedUpdate);
    });

    if (m_animation) m_animation->update(m_time.delta);
    if (m_physics) m_physics->interpolate(m_fixed.alpha);
    m_simulation.run(Stage::LateUpdate);

    m_renderer.render();
    if (m_ui) m_ui->endFrame();
    return true;
}

void DefaultApplication::stop() {
    m_simulation.run(Stage::Shutdown);
}

void DefaultApplicationPlugin::build(App& app) {
    app.insertResourceAs<Application, DefaultApplication>(
        app.resource<EventLoop>(), app.resource<SceneRenderer>(), app.resource<Simulation>(),
        app.resource<Time>(), app.resource<FixedTime>(),
        app.tryResource<PhysicsSimulation>(), app.tryResource<AnimationSystem>(),
        app.tryResource<CameraController>(), app.tryResource<UiLayer>());
}

}
