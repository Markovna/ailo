#pragma once

#include "PhysicsComponents.h"
#include "PhysicsWorld.h"

namespace ailo {

class App;

// Requires:  nothing.
// Resources: PhysicsWorld, PhysicsBodyHooks (removes Jolt bodies when PhysicsBody / RigidBody / Collider go away,
//            and rebuilds them when RigidBody / Collider are patched or replaced), PhysicsSimulation.
// PhysicsSimulation::step: physics::fixedUpdate, which, in this order,
//            creates bodies for new RigidBody + Collider + TransformComponent entities (adds PhysicsBody),
//            pushes kinematic targets and teleports (transforms written by gameplay) to Jolt,
//            PhysicsWorld::step(dt), then reads back the poses of dynamic bodies.
// PhysicsSimulation::interpolate: writes the pose of dynamic bodies, interpolated by alpha, into their world transform
//            (hierarchy::setWorld, so children follow).
//
// Dynamic bodies own their transform: put them at the root, or under parents that do not move. A world transform
// that changes for any other reason (e.g. a moving parent) is treated as a teleport.
struct PhysicsPlugin {
    PhysicsSettings settings;

    void build(App& app);
};

}
