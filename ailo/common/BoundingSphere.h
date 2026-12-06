#pragma once
#include <cmath>

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/gtc/constants.hpp>

namespace ailo {

// xyz center, w radius.
inline glm::vec4 boundingSphere(const glm::vec3& position, float radius) {
    return { position, radius };
}

// Smallest sphere (xyz center, w radius) around a cone capped at range. Up to 45 degrees the apex and the rim lie on
// it; wider cones are bounded by the rim circle alone.
inline glm::vec4 boundingSphere(const glm::vec3& apex, const glm::vec3& direction, float range, float halfAngle) {
    const float angle = std::abs(halfAngle);
    if (angle >= glm::half_pi<float>()) {
        return { apex, range };
    }
    if (angle <= glm::quarter_pi<float>()) {
        const float radius = range / (2.0f * std::cos(angle));
        return { apex + direction * radius, radius };
    }
    return { apex + direction * (range * std::cos(angle)), range * std::sin(angle) };
}

}
