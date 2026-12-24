#include "app/App.h"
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
    Entity moving {};
    Entity frozen {};
    app.addSystem(Stage::Startup, [&](Scene& scene) {
           moving = scene.addEntity();
           scene.addComponent<Position>(moving);
           scene.addComponent<Velocity>(moving, 1.0f);
           frozen = scene.addEntity();
           scene.addComponent<Position>(frozen);
           scene.addComponent<Velocity>(frozen, 1.0f);
           scene.addComponent<Frozen>(frozen);
       })
       .addSystem(Stage::Update, moveUnfrozen)
       .addSystem(Stage::Update, [&](const Query<Position, Exclude<Frozen>, Exclude<Velocity>>& query, AppControl& control) {
           CHECK(!query.contains(moving));
           CHECK(!query.contains(frozen));
           control.requestExit();
       });
    app.run();

    auto& scene = app.world().scene();
    CHECK_EQ(scene.registry().get<Position>(moving).x, 1.0f);
    CHECK_EQ(scene.registry().get<Position>(frozen).x, 0.0f);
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

void testSystemsAndStages() {
    App app;
    app.insertResource(Time { .delta = 0.016f });
    app.insertResource<Counter>();

    std::vector<std::string> order;
    app.addSystem(Stage::Last, [&order] { order.push_back("Last"); })
       .addSystem(Stage::First, tickTime)
       .addSystem(Stage::First, [&order] { order.push_back("First"); })
       .addSystem(Stage::Update, move)
       .addSystem(Stage::Update, [&order](Counter& c, AppControl& control) {
           order.push_back("Update");
           if (++c.value == 3) control.requestExit();
       })
       .addSystem(Stage::Startup, [&order](Scene& scene) {
           order.push_back("Startup");
           auto e = scene.addEntity();
           scene.addComponent<Position>(e);
           scene.addComponent<Velocity>(e, 10.0f);
       })
       .addSystem(Stage::Shutdown, [&order](const Counter* c, Device* optional) {
           CHECK(c && c->value == 3);
           CHECK_EQ(optional, nullptr);
           order.push_back("Shutdown");
       });

    app.run();

    CHECK_EQ(app.resource<Counter>().value, 3);
    const std::vector<std::string> expected {
        "Startup",
        "First", "Update", "Last",
        "First", "Update", "Last",
        "First", "Update", "Last",
        "Shutdown"
    };
    CHECK_EQ(order, expected);

    auto& time = app.resource<Time>();
    for (auto [e, pos] : app.world().scene().view<Position>().each()) {
        CHECK_NEAR(pos.x, 10.0f * time.delta * 3, 1e-4f);
    }
}

void testStartupCanInsertResources() {
    App app;
    int seen = 0;
    app.addSystem(Stage::Startup, [&app] { app.insertResource<Counter>(42); })
       .addSystem(Stage::Update, [&seen](Counter& c, AppControl& control) { seen = c.value; control.requestExit(); });
    app.run();
    CHECK_EQ(seen, 42);
}

void testMissingResourceIsReported() {
    App app;
    app.addSystem(Stage::Update, [](Counter&, const Time&) {}, "needsStuff");

    std::string message;
    try { app.run(); } catch (const std::runtime_error& e) { message = e.what(); }
    CHECK_NE(message.find("needsStuff"), std::string::npos);
    CHECK_NE(message.find("Counter"), std::string::npos);   // first missing param only
    CHECK_EQ(message.find("Time"), std::string::npos);
}

struct CounterPlugin {
    int start = 0;
    int builds = 0;

    void build(App& app) {
        builds++;
        app.insertResource<Counter>(start);
        // Plugins are kept alive by the App, so capturing `this` is safe.
        app.addSystem(Stage::Update, [this](Counter& c, AppControl& control) {
            c.value += 1;
            if (c.value >= start + 2) control.requestExit();
        });
    }
};

struct DependentPlugin {
    void build(App& app) {
        app.addPlugin(CounterPlugin { .start = 100 });   // dependency; ignored if already added
        app.addSystem(Stage::Last, [](Counter& c) { c.value += 1000; });
    }
};

void testPlugins() {
    App app;
    app.addPlugin(CounterPlugin { .start = 10 })
       .addPlugin(DependentPlugin {})
       .addPlugin(CounterPlugin { .start = 99 });   // duplicate, ignored

    CHECK(app.hasPlugin<CounterPlugin>());
    CHECK(app.hasPlugin<DependentPlugin>());

    app.run();
    // frame 1: 10 → 11 → 1011; frame 2: 1012 ≥ 12 → exit, then Last → 2012
    CHECK_EQ(app.resource<Counter>().value, 2012);
}

void testCannotAddSystemsWhileRunning() {
    App app;
    bool threw = false;
    app.addSystem(Stage::Startup, [&app, &threw] {
        try { app.addSystem(Stage::Update, [] {}); } catch (const std::logic_error&) { threw = true; }
    });
    app.addSystem(Stage::First, [](AppControl& c) { c.requestExit(); });
    app.run();
    CHECK(threw);
}

void testAppTeardownOrder() {
    g_log.clear();
    {
        App app;
        auto& device = app.insertResource<Device>("gpu");
        app.insertResource<Renderer>(device);
        app.addSystem(Stage::First, [](AppControl& c) { c.requestExit(); });
        app.run();
    }
    const std::vector<std::string> expected { "Device()", "Renderer()", "~Renderer()", "~Device()" };
    CHECK_EQ(g_log, expected);
}

void testShutdownRunsInReverseOrder() {
    std::vector<std::string> order;
    App app;
    app.addSystem(Stage::Shutdown, [&order] { order.push_back("first registered"); })
       .addSystem(Stage::Shutdown, [&order] { order.push_back("second registered"); })
       .addSystem(Stage::First, [](AppControl& c) { c.requestExit(); });
    app.run();
    const std::vector<std::string> expected { "second registered", "first registered" };
    CHECK_EQ(order, expected);
}

void testFixedUpdate() {
    App app;
    auto& fixed = app.resource<FixedTime>();
    fixed.step = 0.25f;
    fixed.maxDelta = 1.0f;

    const std::array deltas { 0.625f, 0.125f, 0.25f, 10.0f };
    std::vector<std::string> order;
    std::vector<int> stepsPerFrame;
    std::vector<float> alphas;
    int frame = 0;

    app.addSystem(Stage::First, [&](FixedTime& f) {
           f.accumulate(deltas[frame]);
           stepsPerFrame.push_back(0);
       })
       .addSystem(Stage::Update, [&order] { order.push_back("Update"); })
       .addSystem(Stage::FixedUpdate, [&](const FixedTime& f) {
           order.push_back("Fixed");
           stepsPerFrame.back()++;
           CHECK(f.alpha >= 0.0f && f.alpha < 1.0f);
       })
       .addSystem(Stage::PostUpdate, [&order] { order.push_back("PostUpdate"); })
       .addSystem(Stage::Last, [&](const FixedTime& f, AppControl& control) {
           alphas.push_back(f.alpha);
           if (++frame == static_cast<int>(deltas.size())) control.requestExit();
       });
    app.run();

    // 0.625 → 2 steps (0.125 left); +0.125 → 1 step; +0.25 → 1 step; 10 clamped to 1 → 4 steps.
    CHECK((stepsPerFrame == std::vector { 2, 1, 1, 4 }));
    CHECK((alphas == std::vector { 0.5f, 0.0f, 0.0f, 0.0f }));
    CHECK_EQ(fixed.tick, 8);
    CHECK_EQ(fixed.elapsed, 2.0f);

    const std::vector<std::string> firstFrames {
        "Update", "Fixed", "Fixed", "PostUpdate",
        "Update", "Fixed", "PostUpdate",
    };
    REQUIRE(order.size() >= firstFrames.size());
    CHECK(std::equal(firstFrames.begin(), firstFrames.end(), order.begin()));
}

void testFixedUpdateCanRunZeroTimes() {
    App app;
    auto& fixed = app.resource<FixedTime>();
    fixed.step = 0.5f;
    int steps = 0;
    app.addSystem(Stage::First, [](FixedTime& f) { f.accumulate(0.25f); })
       .addSystem(Stage::FixedUpdate, [&steps] { steps++; })
       .addSystem(Stage::Last, [](AppControl& control) { control.requestExit(); });
    app.run();
    CHECK_EQ(steps, 0);
    CHECK_EQ(fixed.alpha, 0.5f);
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

void testLocalPersistsAcrossRuns() {
    g_localCounts.clear();
    App app;
    app.addSystem(Stage::Update, countFrames);
    app.run();
    CHECK((g_localCounts == std::vector { 1, 2, 3 }));
}

void testLocalIsPerSystemInstance() {
    g_localCounts.clear();
    App app;
    app.addSystem(Stage::Update, countFrames)
       .addSystem(Stage::Update, countFrames);
    app.run();
    // Each instance counts on its own; both reach 3 in the third frame.
    CHECK((g_localCounts == std::vector { 1, 1, 2, 2, 3, 3 }));
}

void testMultipleLocalsOfSameType() {
    App app;
    int lastA = 0;
    int lastB = 0;
    app.addSystem(Stage::Update, [&](Local<int> a, const Local<int>& b, AppControl& control) {
        *a += 1;
        *b += 10;
        lastA = *a;
        lastB = *b;
        if (*a == 2) control.requestExit();
    });
    app.run();
    CHECK_EQ(lastA, 2);
    CHECK_EQ(lastB, 20);
}

void testLocalMoveOnly() {
    App app;
    int seen = 0;
    app.addSystem(Stage::Update, [&](Local<std::unique_ptr<int>> ptr, AppControl& control) {
        if (!*ptr) *ptr = std::make_unique<int>(0);
        seen = ++**ptr;
        if (seen == 2) control.requestExit();
    });
    app.run();
    CHECK_EQ(seen, 2);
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

void testSystemList() {
    App app;
    std::vector<std::string> order;

    struct Lists {
        SystemList empty;
        SystemList filled;
    };
    Lists lists {
        .filled = {
            app.bind([&order] { order.push_back("first"); }),
            app.bind([&order] { order.push_back("second"); }),
            app.bind([&order] { order.push_back("third"); }),
        },
    };
    CHECK(order.empty());

    lists.empty();
    CHECK(order.empty());

    lists.filled();
    lists.filled();
    const std::vector<std::string> expected { "first", "second", "third", "first", "second", "third" };
    CHECK_EQ(order, expected);
}

}

void runAppTests() {
    ailo::test::run("app/testWorldResources", testWorldResources);
    ailo::test::run("app/testDestructionOrder", testDestructionOrder);
    ailo::test::run("app/testInsertResourceAs", testInsertResourceAs);
    ailo::test::run("app/testInsertResourceAsDestructionOrder", testInsertResourceAsDestructionOrder);
    ailo::test::run("app/testSystemsAndStages", testSystemsAndStages);
    ailo::test::run("app/testStartupCanInsertResources", testStartupCanInsertResources);
    ailo::test::run("app/testMissingResourceIsReported", testMissingResourceIsReported);
    ailo::test::run("app/testPlugins", testPlugins);
    ailo::test::run("app/testCannotAddSystemsWhileRunning", testCannotAddSystemsWhileRunning);
    ailo::test::run("app/testAppTeardownOrder", testAppTeardownOrder);
    ailo::test::run("app/testShutdownRunsInReverseOrder", testShutdownRunsInReverseOrder);
    ailo::test::run("app/testFixedUpdate", testFixedUpdate);
    ailo::test::run("app/testFixedUpdateCanRunZeroTimes", testFixedUpdateCanRunZeroTimes);
    ailo::test::run("app/testForEachStep", testForEachStep);
    ailo::test::run("app/testAdvanceTime", testAdvanceTime);
    ailo::test::run("app/testQueryExclude", testQueryExclude);
    ailo::test::run("app/testLocalPersistsAcrossRuns", testLocalPersistsAcrossRuns);
    ailo::test::run("app/testLocalIsPerSystemInstance", testLocalIsPerSystemInstance);
    ailo::test::run("app/testMultipleLocalsOfSameType", testMultipleLocalsOfSameType);
    ailo::test::run("app/testLocalMoveOnly", testLocalMoveOnly);
    ailo::test::run("app/testBindInjectsResources", testBindInjectsResources);
    ailo::test::run("app/testBindReportsMissingResource", testBindReportsMissingResource);
    ailo::test::run("app/testBindOptionalResource", testBindOptionalResource);
    ailo::test::run("app/testBindQuerySeesLaterEntities", testBindQuerySeesLaterEntities);
    ailo::test::run("app/testBindLocalIsPerBind", testBindLocalIsPerBind);
    ailo::test::run("app/testBindMultipleLocalsOfSameType", testBindMultipleLocalsOfSameType);
    ailo::test::run("app/testBindMoveOnly", testBindMoveOnly);
    ailo::test::run("app/testSystemList", testSystemList);
}
