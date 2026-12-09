#include "RenderPrep.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/gtc/constants.hpp>

#include "common/BoundingSphere.h"

namespace ailo {

namespace {

constexpr uint64_t kSortKeyMasked = 1ull << 62;
constexpr uint64_t kSortKeyBlended = 1ull << 63;

float clampSpotAngle(float angle) {
  return std::clamp(std::abs(angle), glm::radians(0.5f), glm::half_pi<float>());
}

glm::vec2 spotLightScaleOffset(float inner, float outer) {
  const float outerClamped = clampSpotAngle(outer);
  const float innerClamped = std::min(clampSpotAngle(inner), outerClamped);

  const float cosOuter = glm::cos(outerClamped);
  const float cosInner = glm::cos(innerClamped);
  const float scale = 1.0f / std::max(1.0f / 1024.0f, cosInner - cosOuter);
  const float offset = -cosOuter * scale;

  return { scale, offset };
}

float distanceToSurface(const glm::vec4& sphere, const glm::vec3& point) {
  return std::max(0.0f, glm::length(glm::vec3(sphere) - point) - sphere.w);
}

}

uint32_t computeVisibility(const Aabb& worldBounds, bool castShadows, bool skinned, const Frustum& frustum, std::span<const Frustum> cascades) {
  const auto cascadeCount = static_cast<uint32_t>(cascades.size());
  if (skinned) {
    return visibleInCascade(cascadeCount) - 1u;
  }

  uint32_t visibility = frustum.intersects(worldBounds) ? kVisibleInView : 0u;
  if (castShadows) {
    for (uint32_t i = 0; i < cascadeCount; i++) {
      if (cascades[i].intersects(worldBounds)) visibility |= visibleInCascade(i);
    }
  }
  return visibility;
}

uint64_t makeSortKey(material::BlendingMode blending, float viewDepth) {
  const uint32_t depthBits = std::bit_cast<uint32_t>(std::max(viewDepth, 0.0f));
  if (material::isBlended(blending)) return kSortKeyBlended | (UINT32_MAX - depthBits);
  if (blending == material::BlendingMode::Masked) return kSortKeyMasked | depthBits;
  return depthBits;
}

bool isBlendedSortKey(uint64_t key) {
  return key & kSortKeyBlended;
}

bool isMaskedSortKey(uint64_t key) {
  return key & kSortKeyMasked;
}

glm::vec4 boundingSphere(const RenderLight& light) {
  if (light.type == RenderLight::Type::Point) {
    return boundingSphere(light.position, light.radius);
  }
  return boundingSphere(light.position, light.direction, light.radius, light.outerAngle);
}

LightUniform toLightUniform(const RenderLight& light) {
  const glm::vec4 positionFalloff(light.position, 1.0f / (light.radius * light.radius));
  const glm::vec4 colorIntensity(light.color, light.intensity);
  if (light.type == RenderLight::Type::Point) {
    return {
      .lightPositionFalloff = positionFalloff,
      .lightColorIntensity = colorIntensity,
      .type = 0,
    };
  }
  return {
    .lightPositionFalloff = positionFalloff,
    .lightColorIntensity = colorIntensity,
    .direction = light.direction,
    .type = 1,
    .scaleOffset = spotLightScaleOffset(light.innerAngle, light.outerAngle),
  };
}

FroxelLight toFroxelLight(const RenderLight& light) {
  if (light.type == RenderLight::Type::Point) {
    return { .sphere = boundingSphere(light) };
  }
  const float outer = clampSpotAngle(light.outerAngle);
  const float cosOuter = glm::cos(outer);
  return {
    .sphere = boundingSphere(light),
    .position = light.position,
    .direction = light.direction,
    .invSin = 1.0f / glm::sin(outer),
    .cosSquared = cosOuter * cosOuter,
  };
}

void selectVisibleLights(std::span<const RenderLight> lights, const Frustum& frustum, const glm::vec3& cameraPosition,
                         size_t maxCount, std::vector<uint32_t>& out) {
  out.clear();
  for (uint32_t i = 0; i < lights.size(); i++) {
    if (frustum.intersects(boundingSphere(lights[i]))) {
      out.push_back(i);
    }
  }

  if (out.size() <= maxCount) {
    return;
  }

  std::vector<float> distances(lights.size());
  for (const uint32_t i : out) {
    distances[i] = distanceToSurface(boundingSphere(lights[i]), cameraPosition);
  }
  const auto keep = out.begin() + static_cast<std::ptrdiff_t>(maxCount);
  std::nth_element(out.begin(), keep, out.end(),
    [&](uint32_t a, uint32_t b) { return distances[a] < distances[b]; });
  out.erase(keep, out.end());
}

}
