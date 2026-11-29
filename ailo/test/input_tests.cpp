#include "input/InputSystem.h"
#include "Testing.h"

#include <cstdint>
#include <vector>

using namespace ailo;

namespace {

void testPressMoveRelease() {
    InputSystem input;
    input.pushEvent(TouchPressedEvent { .id = 3, .x = 10.0, .y = 20.0 });
    input.processEvents();

    REQUIRE_EQ(input.touches().size(), size_t(1));
    const Touch* t = input.touch(3);
    REQUIRE(t);
    CHECK(t->pressedThisFrame);
    CHECK(!t->releasedThisFrame);
    CHECK_EQ(t->startX, 10.0);
    CHECK_EQ(t->startY, 20.0);
    CHECK_EQ(t->deltaX, 0.0);

    // Moves within a frame accumulate into the delta.
    input.pushEvent(TouchMovedEvent { .id = 3, .x = 15.0, .y = 20.0 });
    input.pushEvent(TouchMovedEvent { .id = 3, .x = 18.0, .y = 24.0 });
    input.processEvents();
    t = input.touch(3);
    REQUIRE(t);
    CHECK(!t->pressedThisFrame);
    CHECK_EQ(t->x, 18.0);
    CHECK_EQ(t->deltaX, 8.0);
    CHECK_EQ(t->deltaY, 4.0);
    CHECK_EQ(t->startX, 10.0);

    input.processEvents();
    t = input.touch(3);
    REQUIRE(t);
    CHECK_EQ(t->deltaX, 0.0);

    input.pushEvent(TouchReleasedEvent { .id = 3, .x = 19.0, .y = 24.0 });
    input.processEvents();
    t = input.touch(3);
    REQUIRE(t);
    CHECK(t->releasedThisFrame);
    CHECK(!t->canceled);
    CHECK_EQ(t->deltaX, 1.0);

    // A released touch is visible for one frame only.
    input.processEvents();
    CHECK(input.touches().empty());
    CHECK(!input.touch(3));
}

void testTapWithinOneFrame() {
    InputSystem input;
    input.pushEvent(TouchPressedEvent { .id = 0, .x = 1.0, .y = 1.0 });
    input.pushEvent(TouchReleasedEvent { .id = 0, .x = 1.0, .y = 1.0 });
    input.processEvents();

    const Touch* t = input.touch(0);
    REQUIRE(t);
    CHECK(t->pressedThisFrame);
    CHECK(t->releasedThisFrame);

    input.processEvents();
    CHECK(input.touches().empty());
}

void testMultiTouch() {
    InputSystem input;
    input.pushEvent(TouchPressedEvent { .id = 0, .x = 0.0, .y = 0.0 });
    input.pushEvent(TouchPressedEvent { .id = 1, .x = 100.0, .y = 0.0 });
    input.processEvents();
    REQUIRE_EQ(input.touches().size(), size_t(2));
    CHECK_EQ(input.touches()[0].id, 0u);
    CHECK_EQ(input.touches()[1].id, 1u);

    input.pushEvent(TouchMovedEvent { .id = 1, .x = 90.0, .y = 0.0 });
    input.pushEvent(TouchReleasedEvent { .id = 0, .x = 0.0, .y = 0.0 });
    input.processEvents();
    CHECK_EQ(input.touch(1)->deltaX, -10.0);
    CHECK_EQ(input.touch(0)->deltaX, 0.0);
    CHECK(input.touch(0)->releasedThisFrame);

    input.processEvents();
    REQUIRE_EQ(input.touches().size(), size_t(1));
    CHECK_EQ(input.touches()[0].id, 1u);
}

// Ids are reused: a new press with the id of a touch released this frame is a separate touch.
void testIdReuse() {
    InputSystem input;
    input.pushEvent(TouchPressedEvent { .id = 0, .x = 0.0, .y = 0.0 });
    input.processEvents();

    input.pushEvent(TouchReleasedEvent { .id = 0, .x = 0.0, .y = 0.0 });
    input.pushEvent(TouchPressedEvent { .id = 0, .x = 50.0, .y = 50.0 });
    input.pushEvent(TouchMovedEvent { .id = 0, .x = 55.0, .y = 50.0 });
    input.processEvents();

    REQUIRE_EQ(input.touches().size(), size_t(2));
    const Touch* t = input.touch(0);
    REQUIRE(t);
    CHECK(!t->releasedThisFrame);
    CHECK_EQ(t->startX, 50.0);
    CHECK_EQ(t->deltaX, 5.0);
    CHECK_EQ(input.touches()[0].deltaX, 0.0);

    input.processEvents();
    CHECK_EQ(input.touches().size(), size_t(1));
}

// A press for an id that is still down ends the old touch as canceled.
void testLostRelease() {
    InputSystem input;
    input.pushEvent(TouchPressedEvent { .id = 2, .x = 0.0, .y = 0.0 });
    input.processEvents();
    input.pushEvent(TouchPressedEvent { .id = 2, .x = 30.0, .y = 0.0 });
    input.processEvents();

    REQUIRE_EQ(input.touches().size(), size_t(2));
    CHECK(input.touches()[0].releasedThisFrame);
    CHECK(input.touches()[0].canceled);
    CHECK_EQ(input.touch(2)->startX, 30.0);
}

void testCancelAndStrayEvents() {
    InputSystem input;
    std::vector<TouchMovedEvent> moves;
    std::vector<TouchReleasedEvent> releases;
    input.subscribe<TouchMovedEvent>([&](const TouchMovedEvent& e) { moves.push_back(e); });
    input.subscribe<TouchReleasedEvent>([&](const TouchReleasedEvent& e) { releases.push_back(e); });

    // Events for ids that are not down change no state and report no movement.
    input.pushEvent(TouchMovedEvent { .id = 9, .x = 5.0, .y = 5.0 });
    input.pushEvent(TouchReleasedEvent { .id = 9 });
    input.processEvents();
    CHECK(input.touches().empty());
    REQUIRE_EQ(moves.size(), size_t(1));
    CHECK_EQ(moves[0].deltaX, 0.0);

    input.pushEvent(TouchPressedEvent { .id = 4, .x = 0.0, .y = 0.0 });
    input.pushEvent(TouchMovedEvent { .id = 4, .x = 3.0, .y = -2.0 });
    input.pushEvent(TouchReleasedEvent { .id = 4, .x = 3.0, .y = -2.0, .canceled = true });
    input.processEvents();
    REQUIRE_EQ(moves.size(), size_t(2));
    CHECK_EQ(moves[1].deltaX, 3.0);
    CHECK_EQ(moves[1].deltaY, -2.0);
    REQUIRE_EQ(releases.size(), size_t(2));
    CHECK(releases[1].canceled);
    REQUIRE(input.touch(4));
    CHECK(input.touch(4)->canceled);
}

}

void runInputTests() {
    ailo::test::run("input/testPressMoveRelease", testPressMoveRelease);
    ailo::test::run("input/testTapWithinOneFrame", testTapWithinOneFrame);
    ailo::test::run("input/testMultiTouch", testMultiTouch);
    ailo::test::run("input/testIdReuse", testIdReuse);
    ailo::test::run("input/testLostRelease", testLostRelease);
    ailo::test::run("input/testCancelAndStrayEvents", testCancelAndStrayEvents);
}
