#pragma once
#include <cmath>

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/gtc/constants.hpp>

namespace ailo {

struct PointLight {
    glm::vec3 color { 1.0f };
    float intensity = 1.0f;
    float radius = 3.0f;
};

// Shines along the transform's forward vector (local -Z).
struct SpotLight {
    glm::vec3 color { 1.0f };
    float intensity = 1.0f;
    float radius = 3.0f;
    float innerAngle = 0.5f; // radians, half-angle of the full-intensity cone
    float outerAngle = 0.8f; // radians, half-angle at which the light falls to zero
};

// xyz center, w radius.
inline glm::vec4 boundingSphere(const PointLight& light, const glm::vec3& position) {
    return { position, light.radius };
}

// Smallest sphere around the cone capped by the light's range. Up to 45 degrees the apex and the rim lie on it;
// wider cones are bounded by the rim circle alone.
inline glm::vec4 boundingSphere(const SpotLight& light, const glm::vec3& position, const glm::vec3& direction) {
    const float angle = std::abs(light.outerAngle);
    if (angle >= glm::half_pi<float>()) {
        return { position, light.radius };
    }
    if (angle <= glm::quarter_pi<float>()) {
        const float radius = light.radius / (2.0f * std::cos(angle));
        return { position + direction * radius, radius };
    }
    return { position + direction * (light.radius * std::cos(angle)), light.radius * std::sin(angle) };
}

}
