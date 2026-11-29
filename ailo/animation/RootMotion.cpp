#include "RootMotion.h"

#include <algorithm>
#include <cmath>

namespace ailo {

RootMotionDelta blend(const RootMotionDelta& a, const RootMotionDelta& b, float weight) {
    if (weight <= 0.0f) return a;
    if (weight >= 1.0f) return b;
    return {
        .translation = glm::mix(a.translation, b.translation, weight),
        .rotation = glm::slerp(a.rotation, b.rotation, weight)
    };
}

RootMotion::Key RootMotion::sample(float time) const {
    if (keys.size() == 1 || time <= keys.front().time) return keys.front();
    if (time >= keys.back().time) return keys.back();

    const auto hi = std::ranges::upper_bound(keys, time, {}, &Key::time);
    const auto lo = hi - 1;
    const float t = (time - lo->time) / (hi->time - lo->time);
    return { time, glm::mix(lo->position, hi->position, t), glm::slerp(lo->rotation, hi->rotation, t) };
}

RootMotionDelta RootMotion::delta(float from, float to) const {
    if (keys.empty()) return {};
    const Key a = sample(from);
    const Key b = sample(to);
    const glm::quat inverse = glm::inverse(a.rotation);
    return { inverse * (b.position - a.position), glm::normalize(inverse * b.rotation) };
}

RootMotionDelta RootMotion::delta(float from, float to, float duration) const {
    if (keys.empty() || !(duration > 0.0f)) return {};

    const float loops = std::floor(to / duration);
    const float end = to - loops * duration;
    if (loops == 0.0f) return delta(from, end);

    // Each loop the clip leaves at one end and comes back in at the other.
    const float exit = loops > 0.0f ? duration : 0.0f;
    const float entry = duration - exit;
    const RootMotionDelta loop = delta(entry, exit);
    RootMotionDelta result = delta(from, exit);
    for (float i = 1.0f; i < std::abs(loops); i += 1.0f) {
        result = result.then(loop);
    }
    return result.then(delta(entry, end));
}

} // namespace ailo
