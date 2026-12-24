#include "PhysicsPlugin.h"

#include "PhysicsBodies.h"
#include "app/App.h"

namespace ailo {

namespace {

void fixedUpdate(Scene& scene, PhysicsWorld& physics, const FixedTime& fixed) {
    physics::fixedUpdate(scene.registry(), physics, fixed.step);
}

void interpolate(Scene& scene, const FixedTime& fixed) {
    physics::interpolate(scene.registry(), fixed.alpha);
}

}

void PhysicsPlugin::build(App& app) {
    auto& physics = app.insertResource<PhysicsWorld>(settings);
    app.insertResource<PhysicsBodyHooks>(app.world().scene().registry(), physics);

    app.addSystem(Stage::FixedUpdate, fixedUpdate, "PhysicsPlugin::fixedUpdate");
    app.addSystem(Stage::PostUpdate, interpolate, "PhysicsPlugin::interpolate");
}

}
