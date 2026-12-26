#include "PhysicsPlugin.h"

#include "PhysicsBodies.h"
#include "PhysicsSimulation.h"
#include "app/App.h"

namespace ailo {

namespace {

class JoltSimulation final : public PhysicsSimulation {
public:
    JoltSimulation(Scene& scene, PhysicsWorld& physics) : m_scene(scene), m_physics(physics) {}

    void step(float dt) override { physics::fixedUpdate(m_scene.registry(), m_physics, dt); }
    void interpolate(float alpha) override { physics::interpolate(m_scene.registry(), alpha); }

private:
    Scene& m_scene;
    PhysicsWorld& m_physics;
};

}

void PhysicsPlugin::build(App& app) {
    auto& scene = app.world().scene();
    auto& physics = app.insertResource<PhysicsWorld>(settings);
    app.insertResource<PhysicsBodyHooks>(scene.registry(), physics);
    app.insertResourceAs<PhysicsSimulation, JoltSimulation>(scene, physics);
}

}
