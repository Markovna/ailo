#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <stdexcept>

namespace ailo {

struct Time {
    float delta = 0.0f;
    float elapsed = 0.0f;

    float maxDelta = 0.25f;
    float speed = 1.0f;
    bool paused = false;

    float realDelta = 0.0f;
    double realElapsed = 0.0;
};

struct FixedTime {
    float step = 1.0f / 60.0f;
    float maxDelta = 0.25f;

    float accumulator = 0.0f;
    float alpha = 0.0f;
    float elapsed = 0.0f;
    uint64_t tick = 0;

    void accumulate(float delta) { accumulator += std::min(delta, maxDelta); }

    // Runs body once per elapsed step, zero or more times, then updates alpha.
    // During the body, tick and elapsed don't include the current step yet.
    template<std::invocable F>
    void forEachStep(F&& body) {
        if (step <= 0.0f) {
            throw std::logic_error("FixedTime::step must be positive");
        }

        while (accumulator >= step) {
            body();
            accumulator -= step;
            elapsed += step;
            tick++;
        }
        alpha = accumulator / step;
    }
};

// Updates Time from the clock and feeds the frame delta to FixedTime.
inline void advanceTime(Time& time, FixedTime& fixed, double now) {
    time.realDelta = static_cast<float>(now - time.realElapsed);
    time.realElapsed = now;

    time.delta = time.paused ? 0.0f : std::min(time.realDelta, time.maxDelta) * time.speed;
    time.elapsed += time.delta;
    fixed.accumulate(time.delta);
}

}
