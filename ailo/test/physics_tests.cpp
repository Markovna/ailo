#include "physics/PhysicsBodies.h"
#include "physics/PhysicsMath.h"
#include "physics/PhysicsPlugin.h"
#include "physics/PhysicsSimulation.h"
#include "physics/PhysicsWorld.h"
#include "Testing.h"

#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <optional>

#include "app/App.h"
#include "app/Application.h"
#include "app/Simulation.h"
#include "app/Time.h"
#include "ecs/Hierarchy.h"

using namespace ailo;

namespace {

constexpr float kStep = 1.0f / 60.0f;

bool near(float a, float b, float epsilon = 1e-5f) { return std::abs(a - b) <= epsilon; }

bool near(const glm::vec3& a, const glm::vec3& b, float epsilon = 1e-5f) {
    return near(a.x, b.x, epsilon) && near(a.y, b.y, epsilon) && near(a.z, b.z, epsilon);
}

// 200 x 2 x 200 static box whose top face is at y = 0.
JPH::BodyID addFloor(JPH::BodyInterface& bodies) {
    JPH::BodyCreationSettings settings(
        new JPH::BoxShape(JPH::Vec3(100.0f, 1.0f, 100.0f)),
        JPH::RVec3(0.0f, -1.0f, 0.0f), JPH::Quat::sIdentity(),
        JPH::EMotionType::Static, ObjectLayers::NonMoving);
    return bodies.CreateAndAddBody(settings, JPH::EActivation::DontActivate);
}

JPH::BodyID addSphere(JPH::BodyInterface& bodies, const glm::vec3& position, float radius, bool damped = true) {
    JPH::BodyCreationSettings settings(
        new JPH::SphereShape(radius),
        physics::toJoltR(position), JPH::Quat::sIdentity(),
        JPH::EMotionType::Dynamic, ObjectLayers::Moving);
    if (!damped) {
        settings.mLinearDamping = 0.0f;
    }
    return bodies.CreateAndAddBody(settings, JPH::EActivation::Activate);
}

glm::vec3 position(JPH::BodyInterface& bodies, JPH::BodyID id) {
    return physics::toGlm(bodies.GetCenterOfMassPosition(id));
}

void testConversions() {
    const glm::vec3 v(1.0f, -2.0f, 3.5f);
    CHECK(near(physics::toGlm(physics::toJolt(v)), v));
    CHECK(near(physics::toGlm(physics::toJoltR(v)), v));

    // Component order differs: glm::quat is (w, x, y, z), JPH::Quat is (x, y, z, w).
    const glm::quat q = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, -0.5f)));
    const JPH::Quat jq = physics::toJolt(q);
    CHECK(near(jq.GetX(), q.x) && near(jq.GetY(), q.y) && near(jq.GetZ(), q.z) && near(jq.GetW(), q.w));

    // Both libraries must rotate a vector the same way.
    CHECK(near(physics::toGlm(jq * physics::toJolt(v)), q * v, 1e-4f));

    const glm::quat back = physics::toGlm(jq);
    CHECK(near(back.w, q.w) && near(back.x, q.x) && near(back.y, q.y) && near(back.z, q.z));
}

void testSphereRestsOnFloor() {
    constexpr float kRadius = 0.5f;

    PhysicsWorld world;
    auto& bodies = world.bodiesNoLock();

    const JPH::BodyID floor = addFloor(bodies);
    const JPH::BodyID sphere = addSphere(bodies, { 0.0f, 5.0f, 0.0f }, kRadius);
    bodies.SetLinearVelocity(sphere, JPH::Vec3(0.0f, -5.0f, 0.0f));
    world.optimizeBroadPhase();

    float lowestY = 5.0f;
    int steps = 0;
    for (; steps < 600 && bodies.IsActive(sphere); steps++) {
        world.step(kStep);
        lowestY = std::min(lowestY, position(bodies, sphere).y);
    }

    const glm::vec3 rest = position(bodies, sphere);
    std::cout << "sphere at rest after " << steps << " steps, y = " << rest.y << std::endl;

    CHECK(!bodies.IsActive(sphere) && "sphere never went to sleep");
    // Resting contacts are allowed to sink up to the penetration slop.
    const float slop = world.system().GetPhysicsSettings().mPenetrationSlop;
    CHECK_NEAR(rest.y, kRadius, slop + 1e-3f);
    CHECK(near(rest.x, 0.0f, 1e-3f) && near(rest.z, 0.0f, 1e-3f));
    CHECK(lowestY > 0.0f && "sphere tunneled into the floor");

    CHECK_EQ(world.stats().numBodies, 2);
    CHECK_EQ(world.stats().numActiveBodies, 0);

    bodies.RemoveBody(sphere);
    bodies.DestroyBody(sphere);
    bodies.RemoveBody(floor);
    bodies.DestroyBody(floor);
    CHECK_EQ(world.system().GetNumBodies(), 0);
}

// A world that simulates a falling sphere for a few steps: needs the registered collision dispatch.
void simulateCollision(PhysicsWorld& world) {
    auto& bodies = world.bodiesNoLock();
    const JPH::BodyID floor = addFloor(bodies);
    const JPH::BodyID sphere = addSphere(bodies, { 0.0f, 0.4f, 0.0f }, 0.5f);   // starts overlapping the floor
    for (int i = 0; i < 30; i++) {
        world.step(kStep);
    }
    CHECK(position(bodies, sphere).y > 0.4f && "contact did not push the sphere out");
    bodies.RemoveBody(sphere);
    bodies.DestroyBody(sphere);
    bodies.RemoveBody(floor);
    bodies.DestroyBody(floor);
}

void testRuntimeIsRefCounted() {
    {
        std::optional<PhysicsWorld> first(std::in_place);
        PhysicsWorld second;
        first.reset();               // must not unregister Jolt's types while `second` is alive
        simulateCollision(second);
    }
    PhysicsWorld again;              // global state is set up again after the last world is gone
    simulateCollision(again);
}

void testGravity() {
    PhysicsWorld world(PhysicsSettings { .gravity = { 0.0f, 0.0f, 0.0f } });
    CHECK(near(world.gravity(), glm::vec3(0.0f)));

    auto& bodies = world.bodiesNoLock();
    const JPH::BodyID sphere = addSphere(bodies, { 0.0f, 10.0f, 0.0f }, 0.5f);
    for (int i = 0; i < 10; i++) {
        world.step(kStep);
    }
    CHECK(near(position(bodies, sphere), { 0.0f, 10.0f, 0.0f }));

    world.setGravity({ 2.0f, 0.0f, 0.0f });
    CHECK(near(world.gravity(), { 2.0f, 0.0f, 0.0f }));
    world.step(kStep);
    CHECK(position(bodies, sphere).x > 0.0f);

    bodies.RemoveBody(sphere);
    bodies.DestroyBody(sphere);
}

// Runs the simulation and physics without a window or a GPU. Its clock advances by frameDelta on every frame.
class PhysicsApplication final : public Application {
public:
    PhysicsApplication(Simulation& simulation, PhysicsSimulation& physics, Time& time, FixedTime& fixed, double frameDelta)
        : m_simulation(simulation), m_physics(physics), m_time(time), m_fixed(fixed), m_frameDelta(frameDelta) {}

    void start() override { m_simulation.run(Stage::Startup); }
    bool tick() override {
        m_now += m_frameDelta;
        advanceTime(m_time, m_fixed, m_now);
        m_simulation.run(Stage::Update);
        m_fixed.forEachStep([&] {
            m_physics.step(m_fixed.step);
            m_simulation.run(Stage::FixedUpdate);
        });
        m_physics.interpolate(m_fixed.alpha);
        m_simulation.run(Stage::LateUpdate);
        return true;
    }
    void stop() override { m_simulation.run(Stage::Shutdown); }

private:
    Simulation& m_simulation;
    PhysicsSimulation& m_physics;
    Time& m_time;
    FixedTime& m_fixed;
    double m_frameDelta;
    double m_now = 0.0;
};

void insertPhysicsApplication(App& app, double frameDelta) {
    auto& time = app.insertResource<Time>();
    app.insertResourceAs<Application, PhysicsApplication>(
        app.resource<Simulation>(), app.resource<PhysicsSimulation>(), time, app.resource<FixedTime>(), frameDelta);
}

// The plugin steps once per fixed step, with FixedTime::step as dt.
void testPluginStepsOncePerFixedTick() {
    App app;
    app.addPlugin(PhysicsPlugin {});

    JPH::BodyID sphere;
    int fixedTicks = 0;
    int frame = 0;
    glm::vec3 velocity {};

    app.resource<Simulation>()
        .addSystem(app.world(), Stage::Startup, [&](PhysicsWorld& world, FixedTime& fixed) {
            fixed.step = kStep;
            sphere = addSphere(world.bodiesNoLock(), { 0.0f, 100.0f, 0.0f }, 0.5f, false);
        })
        .addSystem(app.world(), Stage::FixedUpdate, [&] { fixedTicks++; })
        .addSystem(app.world(), Stage::LateUpdate, [&](PhysicsWorld& world, AppControl& control) {
            velocity = physics::toGlm(world.bodiesNoLock().GetLinearVelocity(sphere));
            if (++frame == 2) control.requestExit();
        });
    insertPhysicsApplication(app, 2.25 * kStep);
    app.run();

    // 2 frames x 2.25 steps: 2 steps per frame, 0.5 steps left over.
    // (Not 2.5: the second frame would end exactly on a step boundary and float rounding decides the count.)
    CHECK_EQ(fixedTicks, 4);
    const float expected = -9.81f * 4.0f * kStep;   // undamped free fall: v = g * t
    CHECK_NEAR(velocity.y, expected, 1e-3f);

    app.resource<PhysicsWorld>().bodiesNoLock().RemoveBody(sphere);
    app.resource<PhysicsWorld>().bodiesNoLock().DestroyBody(sphere);
}

// ---- ECS sync -------------------------------------------------------------------------------------------------

// A registry wired to a PhysicsWorld, stepped like PhysicsPlugin does.
struct Fixture {
    PhysicsWorld world;
    entt::registry reg;
    PhysicsBodyHooks hooks { reg, world };

    // Bodies are destroyed through the hooks, which must still be connected.
    ~Fixture() { reg.clear(); }

    entt::entity spawn(const Transform& pose, const RigidBody& rb, const Collider& collider) {
        const entt::entity e = reg.create();
        reg.emplace<TransformComponent>(e, pose);
        reg.emplace<RigidBody>(e, rb);
        reg.emplace<Collider>(e, collider);
        return e;
    }

    // 100 x 1 x 100 static floor whose top face is at y = 0.
    entt::entity spawnFloor() {
        return spawn(Transform { .position = { 0.0f, -0.5f, 0.0f } },
                     RigidBody { .motionType = MotionType::Static },
                     Collider { .shape = BoxShape { .halfExtents = { 50.0f, 0.5f, 50.0f } } });
    }

    void tick(int steps = 1) {
        for (int i = 0; i < steps; i++) {
            physics::fixedUpdate(reg, world, kStep);
        }
        physics::interpolate(reg, 1.0f);
    }

    // Steps until the body sleeps; returns false if it never does.
    bool settle(entt::entity e, int maxSteps = 600) {
        tick();
        for (int i = 0; i < maxSteps; i++) {
            if (!world.bodiesNoLock().IsActive(reg.get<PhysicsBody>(e).id)) return true;
            tick();
        }
        return false;
    }

    const Transform& pose(entt::entity e) { return reg.get<TransformComponent>(e).world(); }
    glm::vec3 bodyPosition(entt::entity e) { return position(world.bodiesNoLock(), reg.get<PhysicsBody>(e).id); }
    JPH::uint numBodies() const { return world.system().GetNumBodies(); }
    float slop() const { return world.system().GetPhysicsSettings().mPenetrationSlop; }
};

const RigidBody kFloating { .linearDamping = 0.0f, .angularDamping = 0.0f, .gravityFactor = 0.0f };

void testBodiesAreCreatedOnNextStep() {
    Fixture f;
    const entt::entity e = f.spawn({}, {}, {});
    CHECK(!f.reg.all_of<PhysicsBody>(e));

    f.tick();
    REQUIRE(f.reg.all_of<PhysicsBody>(e));
    const PhysicsBody& body = f.reg.get<PhysicsBody>(e);
    CHECK(!body.id.IsInvalid());
    CHECK_EQ(physics::entityOf(f.world, body.id), e);
    CHECK_EQ(f.numBodies(), 1);

    // Entities missing a Collider are not bodies.
    const entt::entity noCollider = f.reg.create();
    f.reg.emplace<TransformComponent>(noCollider);
    f.reg.emplace<RigidBody>(noCollider);
    f.tick();
    CHECK(!f.reg.all_of<PhysicsBody>(noCollider));
    CHECK_EQ(f.numBodies(), 1);
}

void testBoxFallsAndRestsOnFloor() {
    Fixture f;
    f.spawnFloor();
    const entt::entity box = f.spawn(Transform { .position = { 0.0f, 3.0f, 0.0f } }, {},
                                     Collider { .shape = BoxShape { .halfExtents = glm::vec3(0.5f) } });
    CHECK(f.settle(box));

    // Written back to the ECS, resting on the floor.
    CHECK_NEAR(f.pose(box).position.y, 0.5f, f.slop() + 1e-3f);
    CHECK(near(f.pose(box).position, f.bodyPosition(box), 1e-4f));
}

void testChildrenFollowBody() {
    Fixture f;
    f.spawnFloor();
    const entt::entity root = f.spawn(Transform { .position = { 0.0f, 2.0f, 0.0f } }, {},
                                      Collider { .shape = SphereShape { .radius = 0.5f } });
    const entt::entity child = f.reg.create();
    f.reg.emplace<TransformComponent>(child, Transform { .position = { 0.0f, 1.0f, 0.0f } });
    hierarchy::setParent(f.reg, child, root, hierarchy::Keep::Local);

    CHECK(f.settle(root));
    const Transform& r = f.pose(root);
    CHECK(r.position.y < 1.0f);
    CHECK(near(f.pose(child).position, r.position + r.rotation * glm::vec3(0.0f, 1.0f, 0.0f), 1e-4f));
}

void testRemovingComponentsRemovesBody() {
    Fixture f;
    const entt::entity a = f.spawn({}, kFloating, {});
    const entt::entity b = f.spawn({}, kFloating, {});
    const entt::entity c = f.spawn({}, kFloating, {});
    f.tick();
    CHECK_EQ(f.numBodies(), 3);

    f.reg.destroy(a);
    CHECK_EQ(f.numBodies(), 2);

    f.reg.remove<RigidBody>(b);
    CHECK(!f.reg.all_of<PhysicsBody>(b));
    CHECK_EQ(f.numBodies(), 1);
    f.tick();
    CHECK(!f.reg.all_of<PhysicsBody>(b));   // not recreated without a RigidBody

    f.reg.emplace<RigidBody>(b, kFloating);  // and back
    f.tick();
    CHECK(f.reg.all_of<PhysicsBody>(b));
    CHECK_EQ(f.numBodies(), 2);

    f.reg.remove<Collider>(c);
    CHECK_EQ(f.numBodies(), 1);

    f.reg.clear();
    CHECK_EQ(f.numBodies(), 0);
}

void testPatchRebuildsBody() {
    Fixture f;
    const entt::entity e = f.spawn(Transform { .position = { 0.0f, 10.0f, 0.0f } }, {}, {});
    f.tick(10);
    const float y = f.pose(e).position.y;
    CHECK(y < 10.0f);

    f.reg.patch<RigidBody>(e, [](RigidBody& rb) { rb.motionType = MotionType::Static; });
    CHECK(!f.reg.all_of<PhysicsBody>(e));
    f.tick(10);
    CHECK_EQ(f.reg.get<PhysicsBody>(e).motionType, MotionType::Static);
    CHECK_EQ(f.pose(e).position.y, y);   // static now: stays where it was
    CHECK_EQ(f.numBodies(), 1);

    f.reg.patch<Collider>(e, [](Collider& c) { c.shape = SphereShape { .radius = 2.0f }; });
    f.tick();
    CHECK_EQ(f.numBodies(), 1);
}

void testKinematicFollowsTransform() {
    Fixture f;
    const entt::entity e = f.spawn({}, RigidBody { .motionType = MotionType::Kinematic }, {});
    f.tick();

    hierarchy::setWorld(f.reg, e, Transform { .position = { 3.0f, 0.0f, 0.0f } });
    f.tick();
    CHECK(near(f.bodyPosition(e), { 3.0f, 0.0f, 0.0f }, 1e-4f));
    // It moved with a velocity (so it pushes dynamic bodies), and stops once the target stops changing.
    f.tick();
    const JPH::BodyID id = f.reg.get<PhysicsBody>(e).id;
    CHECK(f.world.bodiesNoLock().GetLinearVelocity(id).IsNearZero());
    // The ECS transform stays the source of truth.
    CHECK_EQ(f.pose(e).position, glm::vec3(3.0f, 0.0f, 0.0f));
}

void testKinematicPushesDynamic() {
    Fixture f;
    const entt::entity pusher = f.spawn(Transform { .position = { -2.0f, 0.0f, 0.0f } },
                                        RigidBody { .motionType = MotionType::Kinematic }, {});
    const entt::entity ball = f.spawn({}, kFloating, Collider { .shape = SphereShape { .radius = 0.5f } });
    f.tick();

    for (int i = 1; i <= 60; i++) {
        hierarchy::setWorld(f.reg, pusher, Transform { .position = { -2.0f + 0.05f * i, 0.0f, 0.0f } });
        f.tick();
    }
    CHECK(f.pose(ball).position.x > 1.0f);
}

void testTeleport() {
    Fixture f;
    const entt::entity e = f.spawn({}, kFloating, {});
    f.tick();

    hierarchy::setWorld(f.reg, e, Transform { .position = { 5.0f, 5.0f, 5.0f } });
    f.tick();
    CHECK(near(f.bodyPosition(e), { 5.0f, 5.0f, 5.0f }, 1e-4f));
    CHECK(near(f.pose(e).position, { 5.0f, 5.0f, 5.0f }, 1e-4f));

    // Static bodies move too (rarely needed: it is expensive for the broad phase).
    const entt::entity wall = f.spawn({}, RigidBody { .motionType = MotionType::Static }, {});
    f.tick();
    hierarchy::setWorld(f.reg, wall, Transform { .position = { 0.0f, 0.0f, 9.0f } });
    f.tick();
    CHECK(near(f.bodyPosition(wall), { 0.0f, 0.0f, 9.0f }, 1e-4f));
}

void testInterpolation() {
    Fixture f;
    RigidBody rb = kFloating;
    rb.linearVelocity = { 1.0f / kStep, 0.0f, 0.0f };   // 1 unit per step
    const entt::entity e = f.spawn({}, rb, Collider { .shape = SphereShape {} });

    f.tick();   // x: 0 -> 1
    physics::interpolate(f.reg, 0.25f);
    CHECK_NEAR(f.pose(e).position.x, 0.25f, 1e-4f);
    physics::interpolate(f.reg, 0.75f);
    CHECK_NEAR(f.pose(e).position.x, 0.75f, 1e-4f);

    // Writing the interpolated pose is not mistaken for a teleport.
    f.tick();   // x: 1 -> 2
    CHECK_NEAR(f.pose(e).position.x, 2.0f, 1e-4f);
    physics::interpolate(f.reg, 0.5f);
    CHECK_NEAR(f.pose(e).position.x, 1.5f, 1e-4f);
}

void testScale() {
    Fixture f;
    f.spawnFloor();
    const entt::entity e = f.spawn(Transform { .position = { 0.0f, 3.0f, 0.0f }, .scale = glm::vec3(2.0f) }, {},
                                   Collider { .shape = SphereShape { .radius = 0.5f } });
    CHECK(f.settle(e));
    CHECK_NEAR(f.pose(e).position.y, 1.0f, f.slop() + 1e-3f);   // radius 0.5 at scale 2

    // A changed scale rebuilds the shape.
    Transform bigger = f.pose(e);
    bigger.scale = glm::vec3(4.0f);
    bigger.position.y = 3.0f;
    hierarchy::setWorld(f.reg, e, bigger);
    CHECK(f.settle(e));
    CHECK_NEAR(f.pose(e).position.y, 2.0f, f.slop() + 1e-3f);

    // Offsets are scaled with the shape: at scale 2 a sphere 1 unit above the origin sits 2 units above it,
    // so resting on the floor (radius 1) puts the origin at y = 1 - 2 = -1.
    const entt::entity offset = f.spawn(Transform { .position = { 10.0f, 5.0f, 0.0f }, .scale = glm::vec3(2.0f) }, {},
                                        Collider { .shape = SphereShape { .radius = 0.5f }, .offset = { 0.0f, 1.0f, 0.0f } });
    CHECK(f.settle(offset));
    CHECK_NEAR(f.pose(offset).position.y, -1.0f, f.slop() + 1e-3f);
}

void testInvalidColliderIsSkipped() {
    Fixture f;
    const entt::entity flat = f.spawn({}, {}, Collider { .shape = BoxShape { .halfExtents = { 1.0f, 0.0f, 1.0f } } });
    const entt::entity point = f.spawn({}, {}, Collider { .shape = SphereShape { .radius = 0.0f } });
    f.tick(3);

    // A PhysicsBody without a body, so the error is reported once instead of every step.
    CHECK(f.reg.get<PhysicsBody>(flat).id.IsInvalid());
    CHECK(f.reg.get<PhysicsBody>(point).id.IsInvalid());
    CHECK_EQ(f.numBodies(), 0);

    // Fixing the collider retries.
    f.reg.patch<Collider>(flat, [](Collider& c) { c.shape = BoxShape { .halfExtents = glm::vec3(1.0f) }; });
    f.tick();
    CHECK(!f.reg.get<PhysicsBody>(flat).id.IsInvalid());
    f.reg.destroy(point);   // destroying a body-less PhysicsBody is fine
    CHECK_EQ(f.numBodies(), 1);
}

void testMassOverride() {
    Fixture f;
    const entt::entity heavy = f.spawn({}, RigidBody { .mass = 50.0f }, {});
    const entt::entity defaultMass = f.spawn({}, {}, Collider { .shape = BoxShape { .halfExtents = glm::vec3(0.5f) } });
    f.tick();

    auto inverseMass = [&](entt::entity entity) {
        JPH::BodyLockRead lock(f.world.system().GetBodyLockInterfaceNoLock(), f.reg.get<PhysicsBody>(entity).id);
        return lock.GetBody().GetMotionProperties()->GetInverseMass();
    };
    CHECK_NEAR(inverseMass(heavy), 1.0f / 50.0f, 1e-5f);
    CHECK_NEAR(inverseMass(defaultMass), 1.0f / 1000.0f, 1e-6f);   // 1 m^3 at the default density
}

void testLockRotation() {
    Fixture f;
    RigidBody spinning = kFloating;
    spinning.angularVelocity = { 1.0f, 2.0f, 3.0f };
    RigidBody locked = spinning;
    locked.lockRotation = true;
    const Collider capsule { .shape = CapsuleShape {} };
    const entt::entity free = f.spawn(Transform { .position = { -5.0f, 0.0f, 0.0f } }, spinning, capsule);
    const entt::entity upright = f.spawn(Transform { .position = { 5.0f, 0.0f, 0.0f } }, locked, capsule);
    f.tick(30);

    CHECK(glm::angle(f.pose(free).rotation) > 0.1f);
    CHECK_NEAR(glm::angle(f.pose(upright).rotation), 0.0f, 1e-4f);
}

// Through the real plugin: bodies are created, simulated and written back as the App runs.
void testPluginSimulatesEntities() {
    App app;
    app.addPlugin(PhysicsPlugin {});

    entt::entity box = entt::null;
    int frames = 0;
    app.resource<Simulation>()
        .addSystem(app.world(), Stage::Startup, [&](Scene& scene) {
            const entt::entity floor = scene.addEntity();
            scene.addComponent<TransformComponent>(floor, Transform { .position = { 0.0f, -0.5f, 0.0f } });
            scene.addComponent<RigidBody>(floor, RigidBody { .motionType = MotionType::Static });
            scene.addComponent<Collider>(floor, Collider { .shape = BoxShape { .halfExtents = { 50.0f, 0.5f, 50.0f } } });

            box = scene.addEntity();
            scene.addComponent<TransformComponent>(box, Transform { .position = { 0.0f, 3.0f, 0.0f } });
            scene.addComponent<RigidBody>(box);
            scene.addComponent<Collider>(box);
        })
        .addSystem(app.world(), Stage::LateUpdate, [&](Scene& scene, PhysicsWorld& physics, AppControl& control) {
            const auto* body = scene.tryGet<PhysicsBody>(box);
            const bool asleep = body && !physics.bodiesNoLock().IsActive(body->id);
            if (asleep || ++frames == 1000) control.requestExit();
        });
    insertPhysicsApplication(app, 1.5 * kStep);
    app.run();

    CHECK(frames < 1000 && "box never came to rest");
    const float y = app.world().scene().get<TransformComponent>(box).world().position.y;
    const float slop = app.resource<PhysicsWorld>().system().GetPhysicsSettings().mPenetrationSlop;
    CHECK_NEAR(y, 0.5f, slop + 1e-3f);
    // The App tears down with live bodies: the hooks remove them while clearing the scene.
}

}

void runPhysicsTests() {
    ailo::test::run("physics/testConversions", testConversions);
    ailo::test::run("physics/testSphereRestsOnFloor", testSphereRestsOnFloor);
    ailo::test::run("physics/testRuntimeIsRefCounted", testRuntimeIsRefCounted);
    ailo::test::run("physics/testGravity", testGravity);
    ailo::test::run("physics/testPluginStepsOncePerFixedTick", testPluginStepsOncePerFixedTick);

    ailo::test::run("physics/testBodiesAreCreatedOnNextStep", testBodiesAreCreatedOnNextStep);
    ailo::test::run("physics/testBoxFallsAndRestsOnFloor", testBoxFallsAndRestsOnFloor);
    ailo::test::run("physics/testChildrenFollowBody", testChildrenFollowBody);
    ailo::test::run("physics/testRemovingComponentsRemovesBody", testRemovingComponentsRemovesBody);
    ailo::test::run("physics/testPatchRebuildsBody", testPatchRebuildsBody);
    ailo::test::run("physics/testKinematicFollowsTransform", testKinematicFollowsTransform);
    ailo::test::run("physics/testKinematicPushesDynamic", testKinematicPushesDynamic);
    ailo::test::run("physics/testTeleport", testTeleport);
    ailo::test::run("physics/testInterpolation", testInterpolation);
    ailo::test::run("physics/testScale", testScale);
    ailo::test::run("physics/testInvalidColliderIsSkipped", testInvalidColliderIsSkipped);
    ailo::test::run("physics/testMassOverride", testMassOverride);
    ailo::test::run("physics/testLockRotation", testLockRotation);
    ailo::test::run("physics/testPluginSimulatesEntities", testPluginSimulatesEntities);
}
