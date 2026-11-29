#pragma once

#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace ailo {

struct RootMotionDelta {
    glm::vec3 translation { 0.0f };
    glm::quat rotation { 1.0f, 0.0f, 0.0f, 0.0f };

    RootMotionDelta then(const RootMotionDelta& next) const {
        return { .translation = translation + rotation * next.translation,
                    .rotation = glm::normalize(rotation * next.rotation) };
    }

    // The same move seen from a parent frame, such as the world, that this one is rotated and scaled in.
    RootMotionDelta in(const glm::quat& frameRotation, const glm::vec3& frameScale) const {
        return { .translation = frameRotation * (frameScale * translation),
                    .rotation = glm::normalize(frameRotation * rotation * glm::inverse(frameRotation)) };
    }

    friend bool operator==(const RootMotionDelta&, const RootMotionDelta&) = default;
};

RootMotionDelta blend(const RootMotionDelta& a, const RootMotionDelta& b, float weight);

struct RootMotion {
    struct Key {
        float time = 0.0f;
        glm::vec3 position { 0.0f };
        glm::quat rotation { 1.0f, 0.0f, 0.0f, 0.0f };
    };

    std::vector<Key> keys;
    float averageSpeed = 0.0f; // the distance the root travels over the clip, per second

    bool empty() const { return keys.empty(); }

    // Between two times of the same pass through the clip, either way.
    RootMotionDelta delta(float from, float to) const;
    // From a time in [0, duration] to one that may be outside it, by as many loops of the clip as that takes.
    RootMotionDelta delta(float from, float to, float duration) const;

private:
    Key sample(float time) const;
};

} // namespace ailo
