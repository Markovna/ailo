#pragma once

#include <algorithm>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "render/model/ModelPackage.h"

namespace modelc {

inline glm::vec3 interpolate(const glm::vec3& a, const glm::vec3& b, float t) { return glm::mix(a, b, t); }
inline glm::quat interpolate(const glm::quat& a, const glm::quat& b, float t) { return glm::slerp(a, b, t); }

template<typename T>
T sample(const std::vector<ailo::model::Key<T>>& keys, float time, const T& fallback) {
    if (keys.empty()) return fallback;
    if (time <= keys.front().time) return keys.front().value;
    if (time >= keys.back().time) return keys.back().value;
    const auto next = std::ranges::upper_bound(keys, time, {}, &ailo::model::Key<T>::time);
    const auto& k1 = *next;
    const auto& k0 = *(next - 1);
    const float range = k1.time - k0.time;
    return interpolate(k0.value, k1.value, range > 0.0f ? (time - k0.time) / range : 0.0f);
}

struct Bind {
    glm::vec3 position;
    glm::quat rotation;
    glm::vec3 scale;
};

inline Bind decompose(const glm::mat4& m) {
    const glm::vec3 scale { glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2])) };
    const glm::mat3 rotation { glm::vec3(m[0]) / scale.x, glm::vec3(m[1]) / scale.y, glm::vec3(m[2]) / scale.z };
    return { glm::vec3(m[3]), glm::quat_cast(rotation), scale };
}

}
