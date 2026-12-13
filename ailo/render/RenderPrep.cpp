#include "RenderPrep.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <ranges>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/gtc/constants.hpp>

namespace ailo {

namespace {

constexpr uint64_t kSortKeyMasked = 1ull << 59;
constexpr uint32_t kSortKeyPriorityShift = 60;
constexpr uint64_t kSortKeyBlended = 1ull << 63;

float distanceToSurface(const glm::vec4& sphere, const glm::vec3& point) {
  return std::max(0.0f, glm::length(glm::vec3(sphere) - point) - sphere.w);
}

}

float clampSpotAngle(float angle) {
  return std::clamp(std::abs(angle), glm::radians(0.5f), glm::half_pi<float>());
}

uint32_t computeVisibility(const Aabb& worldBounds, bool castShadows, bool culling, const Frustum& frustum, std::span<const Frustum> cascades) {
  const auto cascadeCount = static_cast<uint32_t>(cascades.size());
  if (!culling) {
    return castShadows ? visibleInCascade(cascadeCount) - 1u : kVisibleInView;
  }

  uint32_t visibility = frustum.intersects(worldBounds) ? kVisibleInView : 0u;
  if (castShadows) {
    for (uint32_t i = 0; i < cascadeCount; i++) {
      if (cascades[i].intersects(worldBounds)) visibility |= visibleInCascade(i);
    }
  }
  return visibility;
}

uint64_t makeSortKey(material::BlendingMode blending, uint8_t priority, float viewDepth) {
  const uint64_t priorityBits = static_cast<uint64_t>(std::min(priority, kLowestPriority)) << kSortKeyPriorityShift;
  const uint32_t depthBits = std::bit_cast<uint32_t>(std::max(viewDepth, 0.0f));
  if (material::isBlended(blending)) return kSortKeyBlended | priorityBits | (UINT32_MAX - depthBits);
  if (blending == material::BlendingMode::Masked) return priorityBits | kSortKeyMasked | depthBits;
  return priorityBits | depthBits;
}

bool isBlendedSortKey(uint64_t key) {
  return key & kSortKeyBlended;
}

bool isMaskedSortKey(uint64_t key) {
  return key & kSortKeyMasked;
}

FroxelLight toFroxelLight(const RenderLight& light) {
  if (light.type == RenderLight::Type::Point) {
    return { .sphere = light.sphere };
  }
  const float outer = clampSpotAngle(light.outerAngle);
  const float cosOuter = glm::cos(outer);
  return {
    .sphere = light.sphere,
    .position = light.position,
    .direction = light.direction,
    .invSin = 1.0f / glm::sin(outer),
    .cosSquared = cosOuter * cosOuter,
  };
}

size_t selectVisibleLights(std::span<RenderLight> lights, const Frustum& frustum, const glm::vec3& cameraPosition,
                           size_t maxCount, std::vector<float>& distances) {
  const auto visibleEnd = std::ranges::partition(lights,
    [&](const RenderLight& light) { return frustum.intersects(light.sphere); }).begin();
  const std::span<RenderLight> visible(lights.begin(), visibleEnd);
  if (visible.size() <= maxCount) return visible.size();

  distances.resize(visible.size());
  for (size_t i = 0; i < visible.size(); i++) {
    distances[i] = distanceToSurface(visible[i].sphere, cameraPosition);
  }
  auto lightsAndDistances = std::views::zip(visible, distances);
  std::ranges::nth_element(lightsAndDistances, lightsAndDistances.begin() + static_cast<ptrdiff_t>(maxCount), {},
    [](const auto& lightAndDistance) { return std::get<1>(lightAndDistance); });

  return maxCount;
}

}
