#include "RootMotionExtraction.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "ChannelSampling.h"

namespace modelc {

using namespace ailo::model;

namespace {

constexpr float kStill = 1e-6f;

const glm::quat kIdentity { 1.0f, 0.0f, 0.0f, 0.0f };

// The part of q that turns about axis.
glm::quat twist(const glm::quat& q, const glm::vec3& axis) {
    const glm::vec3 along = glm::dot(glm::vec3(q.x, q.y, q.z), axis) * axis;
    const glm::quat result(q.w, along.x, along.y, along.z);
    const float length = glm::length(result);
    return length > kStill ? result / length : kIdentity;
}

glm::quat rotationOf(const glm::mat4& m) {
    return glm::normalize(decompose(m).rotation);
}

}

void extractRootMotion(std::span<const SkeletonNode> skeleton, Clip& clip, const RootMotionSettings& settings) {
    const auto node = std::ranges::find(skeleton, settings.bone, &SkeletonNode::name);
    if (node == skeleton.end()) {
        throw std::runtime_error("root bone \"" + settings.bone + "\" is not in the skeleton");
    }
    const auto channel = std::ranges::find(clip.channels, settings.bone, &Channel::node);
    if (channel == clip.channels.end()) return;

    // The bone's parent in the model's space, at rest: the clip animates only the bone itself.
    glm::mat4 parent(1.0f);
    for (int32_t i = node->parent; i >= 0; i = skeleton[i].parent) {
        parent = skeleton[i].localTransform * parent;
    }
    const glm::mat4 inverseParent = glm::inverse(parent);
    const glm::quat parentRotation = rotationOf(parent);
    const Bind bind = decompose(node->localTransform);

    std::vector<float> times { 0.0f };
    for (const auto& key : channel->positions) times.push_back(key.time);
    for (const auto& key : channel->rotations) times.push_back(key.time);
    std::ranges::sort(times);
    times.erase(std::unique(times.begin(), times.end()), times.end());

    struct Local {
        glm::vec3 position;
        glm::quat rotation;
    };
    std::vector<Local> locals;
    locals.reserve(times.size());
    for (float time : times) {
        locals.push_back({ sample(channel->positions, time, bind.position),
                           sample(channel->rotations, time, bind.rotation) });
    }

    const glm::vec3 startPosition = glm::vec3(parent * glm::vec4(locals.front().position, 1.0f));
    const glm::quat inverseStartRotation = glm::inverse(parentRotation * locals.front().rotation);

    std::vector<RootMotionKey> keys;
    keys.reserve(times.size());
    bool moves = false;
    for (size_t i = 0; i < times.size(); i++) {
        const glm::vec3 position = glm::vec3(parent * glm::vec4(locals[i].position, 1.0f));
        const glm::quat rotation = parentRotation * locals[i].rotation;

        glm::vec3 translation = position - startPosition;
        if (settings.translation == RootTranslation::Horizontal) {
            translation -= glm::dot(translation, settings.up) * settings.up;
        } else if (settings.translation == RootTranslation::None) {
            translation = glm::vec3(0.0f);
        }

        glm::quat turn = glm::normalize(rotation * inverseStartRotation);
        if (settings.rotation == RootRotation::Yaw) {
            turn = twist(turn, settings.up);
        } else if (settings.rotation == RootRotation::None) {
            turn = kIdentity;
        }

        moves |= glm::length(translation) > kStill || 1.0f - std::abs(turn.w) > kStill;
        keys.push_back({ times[i], translation, turn });
    }
    if (!moves) return;

    // What is left for the bone is its model transform seen from the moved root, back in its parent's space.
    channel->positions.clear();
    channel->rotations.clear();
    float distance = 0.0f;
    for (size_t i = 0; i < keys.size(); i++) {
        const glm::mat4 root = glm::translate(glm::mat4(1.0f), keys[i].position) * glm::mat4_cast(keys[i].rotation);
        const glm::mat4 correction = inverseParent * glm::inverse(root) * parent;
        channel->positions.push_back({ times[i], glm::vec3(correction * glm::vec4(locals[i].position, 1.0f)) });
        channel->rotations.push_back({ times[i], glm::normalize(rotationOf(correction) * locals[i].rotation) });
        if (i > 0) distance += glm::length(keys[i].position - keys[i - 1].position);
    }

    clip.rootMotion = std::move(keys);
    clip.rootMotionSpeed = clip.duration > 0.0f ? distance / clip.duration : 0.0f;
}

}
