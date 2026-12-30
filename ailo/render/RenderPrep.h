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
#include "Uniforms.h"
#include "common/AABB.h"
#include "common/Frustum.h"
#include "render/material/MaterialEnums.h"

namespace ailo {

inline constexpr uint32_t kVisibleInView = 1u << 0;

constexpr uint32_t visibleInCascade(uint32_t cascade) {
  return 1u << (cascade + 1);
}

// Without culling, worldBounds is ignored: visible in the view, and in every cascade when castShadows.
uint32_t computeVisibility(const Aabb& worldBounds, bool castShadows, bool culling, const Frustum& frustum, std::span<const Frustum> cascades);

uint64_t makeSortKey(material::BlendingMode blending, uint8_t priority, float viewDepth);
bool isBlendedSortKey(uint64_t key);
bool isMaskedSortKey(uint64_t key);

// Clamps to [0.5 degrees, 90 degrees], using the angle's magnitude.
float clampSpotAngle(float angle);

FroxelLight toFroxelLight(const RenderLight& light);
LightUniform toLightUniform(const RenderLight& light);

// Moves the lights inside the frustum to the front of lights and returns how many to use: the visible count, at most
// maxCount. When more than maxCount are visible, the first maxCount are the nearest (distance from the camera to the
// bounding sphere's surface), in no particular order. distances is scratch space.
size_t selectVisibleLights(std::span<RenderLight> lights, const Frustum& frustum, const glm::vec3& cameraPosition,
                           size_t maxCount, std::vector<float>& distances);

}
