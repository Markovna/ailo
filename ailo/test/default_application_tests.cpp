#include "app/App.h"
#include "app/DefaultApplication.h"
#include "app/Game.h"
#include "ecs/AnimationSystem.h"
#include "ecs/CameraController.h"
#include "physics/PhysicsSimulation.h"
#include "platform/EventLoop.h"
#include "render/SceneRenderer.h"
#include "ui/UiLayer.h"
#include "Testing.h"

#include <functional>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace ailo;

namespace {

using Log = std::vector<std::string>;

struct FakeEventLoop final : EventLoop {
    explicit FakeEventLoop(Log& log) : log(log) {}

    void pump() override { log.push_back("events.pump"); }
    void wait() override {
        log.push_back("events.wait");
        onWait();
    }
    void processInput() override { log.push_back("events.processInput"); }
    bool canRender() const override { return renderable; }
    bool shouldClose() const override { return closed; }
    double now() const override { return time; }

    Log& log;
    std::function<void()> onWait = [] {};
    bool renderable = true;
    bool closed = false;
    double time = 0.0;
};

struct FakePhysics final : PhysicsSimulation {
    explicit FakePhysics(Log& log) : log(log) {}

    void step(float dt) override {
        log.push_back("physics.step");
        stepDt = dt;
    }
    void interpolate(float a) override {
        log.push_back("physics.interpolate");
        alpha = a;
    }

    Log& log;
    float stepDt = -1.0f;
    float alpha = -1.0f;
};

struct FakeAnimation final : AnimationSystem {
    explicit FakeAnimation(Log& log) : log(log) {}

    void update(float dt) override {
        log.push_back("animation.update");
        updateDt = dt;
    }

    Log& log;
    float updateDt = -1.0f;
};

struct FakeCamera final : CameraController {
    explicit FakeCamera(Log& log) : log(log) {}

    void update(float dt) override {
        log.push_back("camera.update");
        updateDt = dt;
    }

    Log& log;
    float updateDt = -1.0f;
};

struct FakeUi final : UiLayer {
    explicit FakeUi(Log& log) : log(log) {}

    void beginFrame(float dt) override {
        log.push_back("ui.beginFrame");
        frameDt = dt;
    }
    void endFrame() override { log.push_back("ui.endFrame"); }

    Log& log;
    float frameDt = -1.0f;
};

struct FakeRenderer final : SceneRenderer {
    explicit FakeRenderer(Log& log) : log(log) {}

    void render() override { log.push_back("renderer.render"); }

    Log& log;
};

struct FakeGame final : Game {
    explicit FakeGame(Log& log) : log(log) {}

    void start() override { log.push_back("game.start"); }
    void update(float dt) override {
        log.push_back("game.update");
        updateDt = dt;
    }
    void fixedUpdate(float dt) override {
        log.push_back("game.fixedUpdate");
        fixedDt = dt;
    }
    void lateUpdate(float dt) override {
        log.push_back("game.lateUpdate");
        lateDt = dt;
    }
    void stop() override { log.push_back("game.stop"); }

    Log& log;
    float updateDt = -1.0f;
    float fixedDt = -1.0f;
    float lateDt = -1.0f;
};

// Every dependency of a DefaultApplication. The deltas used with it are exact in binary, so results compare with ==.
struct Fixture {
    Log log;
    FakeEventLoop events { log };
    FakePhysics physics { log };
    FakeAnimation animation { log };
    FakeCamera camera { log };
    FakeUi ui { log };
    FakeRenderer renderer { log };
    FakeGame game { log };
    Time time { .maxDelta = 1.0f };
    FixedTime fixed { .step = 0.25f, .maxDelta = 1.0f };

    DefaultApplication application() {
        return DefaultApplication(events, renderer, game, time, fixed, &physics, &animation, &camera, &ui);
    }

    // Returns the calls of a tick that starts dt seconds after the previous one.
    Log tick(DefaultApplication& application, double dt) {
        log.clear();
        events.time += dt;
        CHECK(application.tick());
        return log;
    }
};

Log fullFrame(int fixedSteps) {
    Log calls { "events.pump", "events.processInput", "ui.beginFrame", "camera.update", "game.update" };
    for (int i = 0; i < fixedSteps; i++) {
        calls.insert(calls.end(), { "physics.step", "game.fixedUpdate" });
    }
    calls.insert(calls.end(), { "animation.update", "physics.interpolate", "game.lateUpdate",
                                "renderer.render", "ui.endFrame" });
    return calls;
}

Log fullFrameWithout(int fixedSteps, std::initializer_list<std::string_view> prefixes) {
    Log calls = fullFrame(fixedSteps);
    for (const std::string_view prefix : prefixes) {
        std::erase_if(calls, [prefix](const std::string& call) { return call.starts_with(prefix); });
    }
    return calls;
}

void testFrameOrder() {
    Fixture f;
    auto application = f.application();
    CHECK_EQ(f.tick(application, 0.125), fullFrame(0));
    CHECK_EQ(f.tick(application, 0.125), fullFrame(1));
    CHECK_EQ(f.tick(application, 0.5), fullFrame(2));
    CHECK_EQ(f.fixed.tick, 3);
}

void testStartAndStop() {
    Fixture f;
    auto application = f.application();
    application.start();
    CHECK_EQ(f.log, Log { "game.start" });
    f.log.clear();
    application.stop();
    CHECK_EQ(f.log, Log { "game.stop" });
}

void testOptionalInterfaces() {
    auto frame = [](bool physics, bool animation, bool camera, bool ui) {
        Fixture f;
        DefaultApplication application(f.events, f.renderer, f.game, f.time, f.fixed,
                                       physics ? &f.physics : nullptr, animation ? &f.animation : nullptr,
                                       camera ? &f.camera : nullptr, ui ? &f.ui : nullptr);
        return f.tick(application, 0.25);
    };
    CHECK_EQ(frame(false, true, true, true), fullFrameWithout(1, { "physics." }));
    CHECK_EQ(frame(true, false, true, true), fullFrameWithout(1, { "animation." }));
    CHECK_EQ(frame(true, true, false, true), fullFrameWithout(1, { "camera." }));
    CHECK_EQ(frame(true, true, true, false), fullFrameWithout(1, { "ui." }));
    CHECK_EQ(frame(false, false, false, false), fullFrameWithout(1, { "physics.", "animation.", "camera.", "ui." }));
}

void testWaitsUntilItCanRender() {
    Fixture f;
    auto application = f.application();
    f.events.renderable = false;
    int waits = 0;
    f.events.onWait = [&] {
        f.events.time += 0.125;
        f.events.renderable = ++waits == 2;
    };

    Log expected = fullFrame(1);
    expected.insert(expected.begin() + 1, 2, "events.wait");
    CHECK_EQ(f.tick(application, 0.0), expected);
    // The clock is read after the wait.
    CHECK_EQ(f.time.realDelta, 0.25f);
}

void testClosingEndsTheFrame() {
    Fixture f;
    auto application = f.application();
    f.events.time = 0.5;
    f.events.closed = true;
    CHECK(!application.tick());
    CHECK_EQ(f.log, Log { "events.pump" });
    CHECK_EQ(f.time.realElapsed, 0.0);
}

void testClosingWhileWaiting() {
    Fixture f;
    auto application = f.application();
    f.events.renderable = false;
    f.events.onWait = [&] { f.events.closed = true; };
    CHECK(!application.tick());
    CHECK_EQ(f.log, (Log { "events.pump", "events.wait" }));
}

void testDeltas() {
    Fixture f;
    auto application = f.application();
    f.time.speed = 0.5f;
    f.tick(application, 0.75);
    CHECK_EQ(f.ui.frameDt, 0.75f);
    CHECK_EQ(f.camera.updateDt, 0.375f);
    CHECK_EQ(f.game.updateDt, 0.375f);
    CHECK_EQ(f.physics.stepDt, 0.25f);
    CHECK_EQ(f.game.fixedDt, 0.25f);
    CHECK_EQ(f.animation.updateDt, 0.375f);
    CHECK_EQ(f.physics.alpha, 0.5f);
    CHECK_EQ(f.game.lateDt, 0.375f);

    f.time.paused = true;
    CHECK_EQ(f.tick(application, 0.5), fullFrame(0));
    CHECK_EQ(f.ui.frameDt, 0.5f);
    CHECK_EQ(f.camera.updateDt, 0.0f);
    CHECK_EQ(f.game.updateDt, 0.0f);
    CHECK_EQ(f.animation.updateDt, 0.0f);
    CHECK_EQ(f.physics.alpha, 0.5f);
    CHECK_EQ(f.game.lateDt, 0.0f);
}

struct Missing {
    bool events = false;
    bool renderer = false;
    bool game = false;
    bool time = false;
};

// The message of the exception that adding DefaultApplicationPlugin throws, empty if it doesn't.
std::string pluginError(Missing missing) {
    Log log;
    App app;
    if (!missing.events) app.insertResourceAs<EventLoop, FakeEventLoop>(log);
    if (!missing.renderer) app.insertResourceAs<SceneRenderer, FakeRenderer>(log);
    if (!missing.game) app.insertResourceAs<Game, FakeGame>(log);
    if (!missing.time) app.insertResource<Time>();
    try {
        app.addPlugin(DefaultApplicationPlugin {});
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    CHECK(app.tryResource<Application>() != nullptr);
    return {};
}

void testPluginRequirements() {
    CHECK_EQ(pluginError({}), "");
    CHECK(pluginError({ .events = true }).contains("EventLoop"));
    CHECK(pluginError({ .renderer = true }).contains("SceneRenderer"));
    CHECK(pluginError({ .game = true }).contains("Game"));
    CHECK(pluginError({ .time = true }).contains("Time"));
}

void testPluginWiresOptionalInterfaces() {
    Log log;
    App app;
    auto& events = app.insertResourceAs<EventLoop, FakeEventLoop>(log);
    app.insertResource<Time>();
    app.insertResourceAs<SceneRenderer, FakeRenderer>(log);
    app.insertResourceAs<PhysicsSimulation, FakePhysics>(log);
    app.insertResourceAs<AnimationSystem, FakeAnimation>(log);
    app.insertResourceAs<CameraController, FakeCamera>(log);
    app.insertResourceAs<UiLayer, FakeUi>(log);
    app.insertResourceAs<Game, FakeGame>(log);
    app.resource<FixedTime>().step = 0.125f;
    app.addPlugin(DefaultApplicationPlugin {});

    events.time = 0.125;
    CHECK(app.resource<Application>().tick());
    CHECK_EQ(log, fullFrame(1));
}

}

void runDefaultApplicationTests() {
    ailo::test::run("default_application/testFrameOrder", testFrameOrder);
    ailo::test::run("default_application/testStartAndStop", testStartAndStop);
    ailo::test::run("default_application/testOptionalInterfaces", testOptionalInterfaces);
    ailo::test::run("default_application/testWaitsUntilItCanRender", testWaitsUntilItCanRender);
    ailo::test::run("default_application/testClosingEndsTheFrame", testClosingEndsTheFrame);
    ailo::test::run("default_application/testClosingWhileWaiting", testClosingWhileWaiting);
    ailo::test::run("default_application/testDeltas", testDeltas);
    ailo::test::run("default_application/testPluginRequirements", testPluginRequirements);
    ailo::test::run("default_application/testPluginWiresOptionalInterfaces", testPluginWiresOptionalInterfaces);
}
