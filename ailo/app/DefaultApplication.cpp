#include "DefaultApplication.h"

#include "App.h"
#include "Simulation.h"
#include "Time.h"
#include "ecs/AnimationSystem.h"
#include "physics/PhysicsSimulation.h"
#include "platform/EventLoop.h"
#include "render/RenderAPI.h"
#include "render/SceneRenderer.h"
#include "render/WindowSwapChain.h"
#include "ui/UiLayer.h"
#include "utils/Tracing.h"

namespace ailo {

DefaultApplication::DefaultApplication(EventLoop& events, RenderAPI& renderAPI, const WindowSwapChain& window,
                                       SceneRenderer& renderer, Simulation& simulation,
                                       Time& time, FixedTime& fixed,
                                       PhysicsSimulation* physics, AnimationSystem* animation,
                                       UiLayer* ui)
    : m_events(events), m_renderAPI(renderAPI), m_window(window), m_renderer(renderer), m_simulation(simulation),
      m_time(time), m_fixed(fixed),
      m_physics(physics), m_animation(animation), m_ui(ui) {}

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
    m_simulation.run(Stage::Update);

    m_fixed.forEachStep([&] {
        if (m_physics) m_physics->step(m_fixed.step);
        m_simulation.run(Stage::FixedUpdate);
    });

    if (m_animation) m_animation->update(m_time.delta);
    if (m_physics) m_physics->interpolate(m_fixed.alpha);
    m_simulation.run(Stage::LateUpdate);

    const auto& swapChain = m_window.swapChain;
    if (swapChain && m_renderAPI.beginFrame(swapChain)) {
        const RenderTargetHandle target = swapChain->getRenderTarget();
        m_renderer.render(target);
        if (m_ui) m_ui->render(target);
        m_renderAPI.endFrame();
    }
    if (m_ui) m_ui->endFrame();
    return true;
}

void DefaultApplication::stop() {
    m_simulation.run(Stage::Shutdown);
}

void DefaultApplicationPlugin::build(App& app) {
    app.insertResourceAs<Application, DefaultApplication>(
        app.resource<EventLoop>(), app.resource<RenderAPI>(), app.resource<WindowSwapChain>(),
        app.resource<SceneRenderer>(), app.resource<Simulation>(),
        app.resource<Time>(), app.resource<FixedTime>(),
        app.tryResource<PhysicsSimulation>(), app.tryResource<AnimationSystem>(), app.tryResource<UiLayer>());
}

}
