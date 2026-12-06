#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "Froxelizer.h"
#include "RenderScene.h"
#include "ShadowMapManager.h"
#include "common/AABB.h"
#include "common/Frustum.h"
#include "render/material/MaterialEnums.h"

namespace ailo {

struct LightUniform {
  glm::vec4 lightPositionFalloff;
  glm::vec4 lightColorIntensity;
  glm::vec3 direction;
  uint32_t type; // 0-point, 1-spot
  glm::vec2 scaleOffset; // spot light only
  float __padding0;
  float __padding1;
};

inline constexpr uint32_t kVisibleInView = 1u << 0;

constexpr uint32_t visibleInCascade(uint32_t cascade) {
  return 1u << (cascade + 1);
}

struct CullingFrusta {
  Frustum view;
  std::array<Frustum, kMaxShadowCascades> cascades;
  uint32_t cascadeCount = 0;
};

// Skinned objects are visible everywhere: their bind-pose bounds don't follow the animation.
uint32_t computeVisibility(const Aabb& worldBounds, bool castShadows, bool skinned, const CullingFrusta& frusta);

// Opaque, then masked, then blended. Opaque and masked sort front to back, blended back to front.
uint64_t makeSortKey(material::BlendingMode blending, float viewDepth);
bool isBlendedSortKey(uint64_t key);
bool isMaskedSortKey(uint64_t key);

glm::vec4 boundingSphere(const RenderLight& light);
LightUniform toLightUniform(const RenderLight& light);
FroxelLight toFroxelLight(const RenderLight& light);

// Frustum-culls, then keeps the maxCount lights closest to the camera (distance to the bounding sphere's surface).
// Writes indices into lights.
void selectVisibleLights(std::span<const RenderLight> lights, const Frustum& frustum, const glm::vec3& cameraPosition,
                         size_t maxCount, std::vector<uint32_t>& out);

}
