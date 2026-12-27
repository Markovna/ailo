#include "app/App.h"
#include "app/Application.h"
#include "ecs/Transform.h"
#include "Testing.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace ailo;

namespace {

std::vector<std::string> g_log;

struct Counter { int value = 0; };
struct Position { float x = 0; };
struct Velocity { float dx = 0; };

// Non-movable, non-copyable: resources are constructed in place.
struct Device {
    explicit Device(std::string name) : name(std::move(name)) { g_log.push_back("Device()"); }
    ~Device() { g_log.push_back("~Device()"); }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    std::string name;
};

struct Renderer {
    explicit Renderer(Device& device) : device(device) { g_log.push_back("Renderer()"); }
    ~Renderer() { g_log.push_back("~Renderer()"); }
    Device& device;
};

// Has no virtual destructor, and isn't at offset 0 of Disk.
struct Storage {
    virtual std::string path() const = 0;

protected:
    ~Storage() = default;
};

struct Drive {
    virtual ~Drive() = default;
    int sectors = 0;
};

struct Disk final : Drive, Storage {
    explicit Disk(std::string path) : m_path(std::move(path)) { g_log.push_back("Disk()"); }
    ~Disk() override { g_log.push_back("~Disk()"); }
    std::string path() const override { return m_path; }

private:
    std::string m_path;
};

// Runs only systems, until one of them requests exit.
class SystemApplication final : public Application {
public:
    explicit SystemApplication(Simulation& simulation) : m_simulation(simulation) {}

    void start() override { m_simulation.run(Stage::Startup); }
    bool tick() override {
        m_simulation.run(Stage::Update);
        return true;
    }
    void stop() override { m_simulation.run(Stage::Shutdown); }

private:
    Simulation& m_simulation;
};

// Returns the Simulation that the application runs.
Simulation& insertSystemApplication(App& app) {
    auto& simulation = app.resource<Simulation>();
    app.insertResourceAs<Application, SystemApplication>(simulation);
    return simulation;
}

void tickTime(Time& time) { time.elapsed += time.delta; }

void move(Query<Position, Velocity> query, const Time& time) {
    for (auto [entity, pos, vel] : query.each()) {
        pos.x += vel.dx * time.delta;
    }
}

struct Frozen {};

void moveUnfrozen(Query<Position, Velocity, Exclude<Frozen>> query) {
    for (auto [entity, pos, vel] : query.each()) {
        pos.x += vel.dx;
    }
}

void testQueryExclude() {
    App app;
    auto& scene = app.world().scene();
    const Entity moving = scene.addEntity();
    scene.addComponent<Position>(moving);
    scene.addComponent<Velocity>(moving, 1.0f);
    const Entity frozen = scene.addEntity();
    scene.addComponent<Position>(frozen);
    scene.addComponent<Velocity>(frozen, 1.0f);
    scene.addComponent<Frozen>(frozen);
    const Entity still = scene.addEntity();
    scene.addComponent<Position>(still);

    app.bind(moveUnfrozen)();
    CHECK_EQ(scene.get<Position>(moving).x, 1.0f);
    CHECK_EQ(scene.get<Position>(frozen).x, 0.0f);

    app.bind([&](const Query<Position, Exclude<Frozen>, Exclude<Velocity>>& query) {
        CHECK(!query.contains(moving));
        CHECK(!query.contains(frozen));
        CHECK(query.contains(still));
    })();
}

void testWorldResources() {
    World world;
    auto& counter = world.insertResource<Counter>(5);
    CHECK_EQ(counter.value, 5);
    CHECK(world.hasResource<Counter>());
    CHECK(!world.hasResource<Time>());
    CHECK_EQ(world.tryResource<Time>(), nullptr);

    auto* before = &world.resource<Counter>();
    world.insertResource<Position>();
    world.insertResource<Velocity>();
    world.insertResource<std::vector<int>>();
    CHECK_EQ(before, &world.resource<Counter>());  // references stay stable across inserts

    bool threw = false;
    try { world.insertResource<Counter>(); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);

    threw = false;
    try { world.resource<Time>(); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
}

void logPositionDestroyed(entt::registry&, entt::entity) {
    g_log.push_back("~Position");
}

void testDestructionOrder() {
    g_log.clear();
    {
        World world;
        auto& device = world.insertResource<Device>("gpu");
        world.insertResource<Renderer>(device);

        auto entity = world.scene().addEntity();
        world.scene().addComponent<Position>(entity);
        world.scene().onDestroy<Position>().connect<&logPositionDestroyed>();
    }
    const std::vector<std::string> expected { "Device()", "Renderer()", "~Position", "~Renderer()", "~Device()" };
    CHECK_EQ(g_log, expected);
}

void testInsertResourceAs() {
    World world;
    Disk& disk = world.insertResourceAs<Storage, Disk>("c:/");

    Storage* storage = world.tryResource<Storage>();
    REQUIRE(storage != nullptr);
    CHECK(static_cast<void*>(storage) != static_cast<void*>(&disk));
    CHECK(storage == &disk);
    CHECK_EQ(storage->path(), "c:/");
    CHECK_EQ(&world.resource<Storage>(), storage);

    CHECK(!world.hasResource<Disk>());
    CHECK_EQ(world.tryResource<Disk>(), nullptr);

    CHECK_THROWS((world.insertResourceAs<Storage, Disk>("d:/")));
    CHECK_EQ(world.resource<Storage>().path(), "c:/");
}

void testInsertResourceAsDestructionOrder() {
    g_log.clear();
    {
        App app;
        auto& device = app.insertResource<Device>("gpu");
        app.insertResourceAs<Storage, Disk>("c:/");
        app.insertResource<Renderer>(device);
    }
    const std::vector<std::string> expected {
        "Device()", "Disk()", "Renderer()", "~Renderer()", "~Disk()", "~Device()"
    };
    CHECK_EQ(g_log, expected);
}

void testSystems() {
    App app;
    app.insertResource(Time { .delta = 0.016f });
    app.insertResource<Counter>();

    std::vector<std::string> order;
    insertSystemApplication(app)
        .addSystem(app.world(), Stage::Startup, [&order](Scene& scene) {
            order.push_back("start");
            auto e = scene.addEntity();
            scene.addComponent<Position>(e);
            scene.addComponent<Velocity>(e, 10.0f);
        })
        .addSystem(app.world(), Stage::Update, tickTime)
        .addSystem(app.world(), Stage::Update, move)
        .addSystem(app.world(), Stage::Update, [&order](Counter& c, AppControl& control) {
            order.push_back("tick");
            if (++c.value == 3) control.requestExit();
        })
        .addSystem(app.world(), Stage::Shutdown, [&order](const Counter* c, Device* optional) {
            CHECK(c && c->value == 3);
            CHECK_EQ(optional, nullptr);
            order.push_back("stop");
        });
    app.run();

    CHECK_EQ(app.resource<Counter>().value, 3);
    CHECK_EQ(order, (std::vector<std::string> { "start", "tick", "tick", "tick", "stop" }));

    auto& time = app.resource<Time>();
    CHECK_NEAR(time.elapsed, time.delta * 3, 1e-6f);
    for (auto [e, pos] : app.world().scene().view<Position>().each()) {
        CHECK_NEAR(pos.x, 10.0f * time.delta * 3, 1e-4f);
    }
}

struct CounterPlugin {
    int start = 0;

    void build(App& app) {
        app.insertResource<Counter>(start);
        // Plugins are kept alive by the App, so capturing `this` is safe.
        insertSystemApplication(app).addSystem(app.world(), Stage::Update, [this](Counter& c, AppControl& control) {
            c.value += 1;
            if (c.value >= start + 1002) control.requestExit();
        });
    }
};

struct DependentPlugin {
    void build(App& app) {
        app.addPlugin(CounterPlugin { .start = 100 });   // dependency; ignored if already added
        app.resource<Counter>().value += 1000;
    }
};

void testPlugins() {
    App app;
    app.addPlugin(CounterPlugin { .start = 10 })
       .addPlugin(DependentPlugin {})
       .addPlugin(CounterPlugin { .start = 99 });   // duplicate, ignored

    CHECK(app.hasPlugin<CounterPlugin>());
    CHECK(app.hasPlugin<DependentPlugin>());
    CHECK_EQ(app.resource<Counter>().value, 1010);

    app.run();
    CHECK_EQ(app.resource<Counter>().value, 1012);
}

void testCannotAddPluginsWhileRunning() {
    App app;
    bool threw = false;
    insertSystemApplication(app).addSystem(app.world(), Stage::Startup, [&app, &threw](AppControl& control) {
        try { app.addPlugin(DependentPlugin {}); } catch (const std::logic_error&) { threw = true; }
        control.requestExit();
    });
    app.run();
    CHECK(threw);
    CHECK(!app.hasPlugin<DependentPlugin>());
}

void testAppTeardownOrder() {
    g_log.clear();
    {
        App app;
        auto& device = app.insertResource<Device>("gpu");
        app.insertResource<Renderer>(device);
        insertSystemApplication(app)
            .addSystem(app.world(), Stage::Update, [](AppControl& control) { control.requestExit(); });
        app.run();
    }
    const std::vector<std::string> expected { "Device()", "Renderer()", "~Renderer()", "~Device()" };
    CHECK_EQ(g_log, expected);
}

void testForEachStep() {
    FixedTime fixed { .step = 0.25f, .maxDelta = 1.0f, .alpha = 0.75f };
    std::vector<uint64_t> ticks;
    std::vector<float> elapsed;
    auto body = [&] {
        ticks.push_back(fixed.tick);
        elapsed.push_back(fixed.elapsed);
        CHECK_EQ(fixed.alpha, 0.75f);
    };

    fixed.accumulate(0.625f);
    fixed.forEachStep(body);
    CHECK((ticks == std::vector<uint64_t> { 0, 1 }));
    CHECK((elapsed == std::vector { 0.0f, 0.25f }));
    CHECK_EQ(fixed.tick, 2);
    CHECK_EQ(fixed.elapsed, 0.5f);
    CHECK_EQ(fixed.accumulator, 0.125f);
    CHECK_EQ(fixed.alpha, 0.5f);

    fixed.accumulate(0.0625f);
    fixed.forEachStep([] { CHECK(false && "less than a step has elapsed"); });
    CHECK_EQ(fixed.tick, 2);
    CHECK_EQ(fixed.alpha, 0.75f);

    // Clamped to maxDelta: 4 steps instead of 40.
    fixed.accumulate(10.0f);
    int steps = 0;
    fixed.forEachStep([&steps] { steps++; });
    CHECK_EQ(steps, 4);
    CHECK_EQ(fixed.tick, 6);
    CHECK_EQ(fixed.alpha, 0.75f);

    fixed.step = 0.0f;
    CHECK_THROWS(fixed.forEachStep([] {}));
}

void testAdvanceTime() {
    Time time { .maxDelta = 0.25f, .realElapsed = 10.0 };
    FixedTime fixed;

    advanceTime(time, fixed, 10.125);
    CHECK_EQ(time.realDelta, 0.125f);
    CHECK_EQ(time.realElapsed, 10.125);
    CHECK_EQ(time.delta, 0.125f);
    CHECK_EQ(time.elapsed, 0.125f);
    CHECK_EQ(fixed.accumulator, 0.125f);

    // The clamp applies to the real delta, before the speed.
    time.speed = 0.5f;
    advanceTime(time, fixed, 12.125);
    CHECK_EQ(time.realDelta, 2.0f);
    CHECK_EQ(time.delta, 0.125f);
    CHECK_EQ(time.elapsed, 0.25f);
    CHECK_EQ(fixed.accumulator, 0.25f);

    time.paused = true;
    advanceTime(time, fixed, 12.25);
    CHECK_EQ(time.realDelta, 0.125f);
    CHECK_EQ(time.realElapsed, 12.25);
    CHECK_EQ(time.delta, 0.0f);
    CHECK_EQ(time.elapsed, 0.25f);
    CHECK_EQ(fixed.accumulator, 0.25f);
}

std::vector<int> g_localCounts;

void countFrames(Local<int> count, AppControl& control) {
    g_localCounts.push_back(++*count);
    if (*count == 3) control.requestExit();
}

void testBindInjectsResources() {
    App app;
    app.insertResource<Counter>(1);
    app.insertResourceAs<Storage, Disk>("c:/");

    std::string path;
    auto system = app.bind([&](Counter& counter, const Storage& storage, const Counter* optional, Scene& scene) {
        counter.value++;
        path = storage.path();
        CHECK_EQ(optional, &counter);
        CHECK_EQ(&scene, &app.world().scene());
    });
    CHECK_EQ(app.resource<Counter>().value, 1);

    system();
    system();
    CHECK_EQ(app.resource<Counter>().value, 3);
    CHECK_EQ(path, "c:/");
}

void testBindReportsMissingResource() {
    App app;
    app.insertResource<Counter>();

    std::string message;
    try {
        app.bind([](Counter&, const Storage&) {}, "needsStorage");
    } catch (const std::runtime_error& e) {
        message = e.what();
    }
    CHECK_NE(message.find("needsStorage"), std::string::npos);
    CHECK_NE(message.find("Storage'"), std::string::npos);
    CHECK_EQ(message.find("Counter"), std::string::npos);
}

void testBindOptionalResource() {
    App app;
    const Counter* seen = nullptr;
    auto readCounter = [&seen](const Counter* counter) { seen = counter; };

    auto before = app.bind(readCounter);
    auto& counter = app.insertResource<Counter>();
    auto after = app.bind(readCounter);

    after();
    CHECK_EQ(seen, &counter);
    before();
    CHECK_EQ(seen, nullptr);
}

void testBindQuerySeesLaterEntities() {
    App app;
    auto system = app.bind(moveUnfrozen);

    auto& scene = app.world().scene();
    const Entity moving = scene.addEntity();
    scene.addComponent<Position>(moving);
    scene.addComponent<Velocity>(moving, 1.0f);
    const Entity frozen = scene.addEntity();
    scene.addComponent<Position>(frozen);
    scene.addComponent<Velocity>(frozen, 1.0f);
    scene.addComponent<Frozen>(frozen);

    system();
    system();
    CHECK_EQ(scene.get<Position>(moving).x, 2.0f);
    CHECK_EQ(scene.get<Position>(frozen).x, 0.0f);
}

void testBindLocalIsPerBind() {
    g_localCounts.clear();
    App app;
    auto a = app.bind(countFrames);
    auto b = app.bind(countFrames);
    a();
    a();
    b();
    // The state moves along with the system.
    auto moved = std::move(a);
    moved();
    CHECK((g_localCounts == std::vector { 1, 2, 1, 3 }));
}

void testBindMultipleLocalsOfSameType() {
    App app;
    int lastA = 0;
    int lastB = 0;
    auto system = app.bind([&](Local<int> a, const Local<int>& b) {
        lastA = *a += 1;
        lastB = *b += 10;
    });
    system();
    system();
    CHECK_EQ(lastA, 2);
    CHECK_EQ(lastB, 20);
}

void testBindMoveOnly() {
    App app;
    app.insertResource<Counter>();
    auto system = app.bind([step = std::make_unique<int>(5)](Counter& counter, Local<std::unique_ptr<int>> runs) {
        if (!*runs) *runs = std::make_unique<int>(0);
        counter.value = ++**runs * *step;
    });
    system();
    system();
    CHECK_EQ(app.resource<Counter>().value, 10);
}

void testStageOrder() {
    App app;
    auto& simulation = app.resource<Simulation>();
    std::string calls;
    // Two plugins, each adding systems to the same stages.
    for (const char plugin : { 'a', 'b' }) {
        for (const Stage stage : { Stage::Startup, Stage::Update, Stage::LateUpdate, Stage::Shutdown }) {
            simulation.addSystem(app.world(), stage, [&calls, plugin] { calls += plugin; });
        }
    }
    CHECK_EQ(calls, "");

    auto callsOf = [&](Stage stage) {
        calls.clear();
        simulation.run(stage);
        return calls;
    };
    CHECK_EQ(callsOf(Stage::Startup), "ab");
    CHECK_EQ(callsOf(Stage::Update), "ab");
    CHECK_EQ(callsOf(Stage::Update), "ab");
    CHECK_EQ(callsOf(Stage::FixedUpdate), "");
    CHECK_EQ(callsOf(Stage::LateUpdate), "ab");
    CHECK_EQ(callsOf(Stage::Shutdown), "ba");
}

void testAddSystemReportsMissingResource() {
    App app;
    std::string message;
    try {
        app.resource<Simulation>().addSystem(app.world(), Stage::Update, [](Counter&) {}, "needsCounter");
    } catch (const std::runtime_error& e) {
        message = e.what();
    }
    CHECK(message.contains("needsCounter"));
    CHECK(message.contains("Counter'"));
}

void testCannotAddSystemsWhileAStageRuns() {
    App app;
    auto& simulation = app.resource<Simulation>();
    int calls = 0;
    simulation.addSystem(app.world(), Stage::Startup, [&app](Simulation& simulation) {
        simulation.addSystem(app.world(), Stage::Update, [] {});
    });
    simulation.addSystem(app.world(), Stage::Update, [&calls] { calls++; });
    CHECK_THROWS(simulation.run(Stage::Startup));

    // The exception ended the stage.
    simulation.addSystem(app.world(), Stage::Update, [&calls] { calls++; });
    simulation.run(Stage::Update);
    CHECK_EQ(calls, 2);
}

void testSystemsAreDestroyedBeforeResources() {
    g_log.clear();
    {
        App app;
        auto& device = app.insertResource<Device>("gpu");
        app.resource<Simulation>()
            .addSystem(app.world(), Stage::Update, [state = std::make_unique<Renderer>(device)] {});
    }
    const std::vector<std::string> expected { "Device()", "Renderer()", "~Renderer()", "~Device()" };
    CHECK_EQ(g_log, expected);
}

// Ends by returning false from the last tick.
struct CountedApplication final : Application {
    CountedApplication(const Tick& current, int ticks) : current(current), ticks(ticks) {}

    void start() override { calls.push_back("start"); }
    bool tick() override {
        calls.push_back("tick " + std::to_string(current.current));
        return --ticks > 0;
    }
    void stop() override { calls.push_back("stop"); }

    const Tick& current;
    int ticks;
    std::vector<std::string> calls;
};

void testRunNeedsApplication() {
    App app;
    CHECK_THROWS(app.run());

    app.addPlugin(CounterPlugin {});
    CHECK(app.hasPlugin<CounterPlugin>());
}

void testRunCallsApplication() {
    App app;
    const auto& tick = app.resource<Tick>();
    auto& application = app.insertResourceAs<Application, CountedApplication>(tick, 3);
    app.run();
    CHECK_EQ(application.calls, (std::vector<std::string> { "start", "tick 0", "tick 1", "tick 2", "stop" }));
    // The tick that ended the app isn't counted.
    CHECK_EQ(tick.current, 2);
}

void testExitFinishesTheTick() {
    App app;
    std::vector<std::string> order;
    insertSystemApplication(app)
        .addSystem(app.world(), Stage::Update, [&order](AppControl& control) {
            order.push_back("exit");
            control.requestExit();
        })
        .addSystem(app.world(), Stage::Update, [&order] { order.push_back("rest of the tick"); })
        .addSystem(app.world(), Stage::Shutdown, [&order] { order.push_back("stop"); });
    app.run();
    CHECK_EQ(order, (std::vector<std::string> { "exit", "rest of the tick", "stop" }));
    CHECK_EQ(app.resource<Tick>().current, 1);
}

void testExitInStartRunsNoTick() {
    App app;
    std::vector<std::string> order;
    insertSystemApplication(app)
        .addSystem(app.world(), Stage::Startup, [&order](AppControl& control) {
            order.push_back("start");
            control.requestExit();
        })
        .addSystem(app.world(), Stage::Update, [&order] { order.push_back("tick"); })
        .addSystem(app.world(), Stage::Shutdown, [&order] { order.push_back("stop"); });
    app.run();
    CHECK_EQ(order, (std::vector<std::string> { "start", "stop" }));
    CHECK_EQ(app.resource<Tick>().current, 0);
}

void testStopIsSkippedOnException() {
    App app;
    bool stopped = false;
    insertSystemApplication(app)
        .addSystem(app.world(), Stage::Update, [] { throw std::runtime_error("tick failed"); })
        .addSystem(app.world(), Stage::Shutdown, [&stopped] { stopped = true; });
    CHECK_THROWS(app.run());
    CHECK(!stopped);
}

struct DeviceApplication final : Application {
    explicit DeviceApplication(Device& device) : device(device) { g_log.push_back("Application()"); }
    ~DeviceApplication() override { g_log.push_back("~Application() of " + device.name); }
    bool tick() override { return false; }
    Device& device;
};

void testApplicationIsDestroyedBeforeItsResources() {
    g_log.clear();
    {
        App app;
        app.insertResourceAs<Application, DeviceApplication>(app.insertResource<Device>("gpu"));
        app.run();
    }
    const std::vector<std::string> expected { "Device()", "Application()", "~Application() of gpu", "~Device()" };
    CHECK_EQ(g_log, expected);
}

}

void runAppTests() {
    ailo::test::run("app/testWorldResources", testWorldResources);
    ailo::test::run("app/testDestructionOrder", testDestructionOrder);
    ailo::test::run("app/testInsertResourceAs", testInsertResourceAs);
    ailo::test::run("app/testInsertResourceAsDestructionOrder", testInsertResourceAsDestructionOrder);
    ailo::test::run("app/testSystems", testSystems);
    ailo::test::run("app/testPlugins", testPlugins);
    ailo::test::run("app/testCannotAddPluginsWhileRunning", testCannotAddPluginsWhileRunning);
    ailo::test::run("app/testAppTeardownOrder", testAppTeardownOrder);
    ailo::test::run("app/testForEachStep", testForEachStep);
    ailo::test::run("app/testAdvanceTime", testAdvanceTime);
    ailo::test::run("app/testQueryExclude", testQueryExclude);
    ailo::test::run("app/testBindInjectsResources", testBindInjectsResources);
    ailo::test::run("app/testBindReportsMissingResource", testBindReportsMissingResource);
    ailo::test::run("app/testBindOptionalResource", testBindOptionalResource);
    ailo::test::run("app/testBindQuerySeesLaterEntities", testBindQuerySeesLaterEntities);
    ailo::test::run("app/testBindLocalIsPerBind", testBindLocalIsPerBind);
    ailo::test::run("app/testBindMultipleLocalsOfSameType", testBindMultipleLocalsOfSameType);
    ailo::test::run("app/testBindMoveOnly", testBindMoveOnly);
    ailo::test::run("app/testStageOrder", testStageOrder);
    ailo::test::run("app/testAddSystemReportsMissingResource", testAddSystemReportsMissingResource);
    ailo::test::run("app/testCannotAddSystemsWhileAStageRuns", testCannotAddSystemsWhileAStageRuns);
    ailo::test::run("app/testSystemsAreDestroyedBeforeResources", testSystemsAreDestroyedBeforeResources);
    ailo::test::run("app/testRunNeedsApplication", testRunNeedsApplication);
    ailo::test::run("app/testRunCallsApplication", testRunCallsApplication);
    ailo::test::run("app/testExitFinishesTheTick", testExitFinishesTheTick);
    ailo::test::run("app/testExitInStartRunsNoTick", testExitInStartRunsNoTick);
    ailo::test::run("app/testStopIsSkippedOnException", testStopIsSkippedOnException);
    ailo::test::run("app/testApplicationIsDestroyedBeforeItsResources", testApplicationIsDestroyedBeforeItsResources);
}
