#pragma once

#include <cstdint>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "Constants.h"
#include "render/lighting/LightingPackage.h"

namespace ailo {

struct PerViewUniforms {
  alignas(16) glm::mat4 projection;
  alignas(16) glm::mat4 projectionInverse;
  alignas(16) glm::mat4 view;
  alignas(16) glm::mat4 viewInverse;

  glm::vec3 lightDirection;
  float __padding0;
  glm::vec4 lightColorIntensity;

  float iblSpecularMaxLod;
  uint32_t lightCount;
  float iblIntensity;
  float exposure;
  glm::vec4 iblSH[lighting::kIrradianceSHCount];

  // Froxel lookup
  glm::vec4 froxelZParams;
  glm::uvec4 froxelFParams;
  uint32_t flags;
  uint32_t __padding1;
  uint32_t __padding2;
  uint32_t __padding3;
};
static_assert(sizeof(PerViewUniforms) % 16 == 0, "std140 rounds the struct up to 16 bytes");

enum class ViewFlags : uint32_t {
  None = 0,
  VisualizeFroxels = 1 << 0
};

struct LightUniform {
  glm::vec4 lightPositionFalloff;
  glm::vec4 lightColorIntensity;
  glm::vec3 direction;
  uint32_t type; // 0-point, 1-spot
  glm::vec2 scaleOffset; // spot light only
  float __padding0;
  float __padding1;
};

struct ShadowCascadeUniform {
  alignas(16) glm::mat4 lightFromWorld;
  // Cascade tile in the atlas: uv * xy + zw.
  glm::vec4 atlasScaleOffset;
};

enum class ShadowFlags : uint32_t {
  None = 0,
  VisualizeCascades = 1 << 0
};

struct ShadowUniforms {
  ShadowCascadeUniform cascades[kMaxShadowCascades];
  // View-space distance where each cascade ends.
  glm::vec4 cascadeSplits;
  uint32_t cascadeCount;
  float cascadeBlend;
  uint32_t flags;
  float __padding0;
};
static_assert(kMaxShadowCascades <= 4, "cascadeSplits holds one split per vec4 component");

struct alignas(64) PerObjectUniforms {
  alignas(16) glm::mat4 model = glm::mat4(1);
  alignas(16) glm::mat4 modelInverse = glm::mat4(1);
  alignas(16) glm::mat4 modelInverseTranspose = glm::mat4(1);
  uint32_t flags;
};

enum class ObjectFlags : uint32_t {
  None = 0,
  SkinningEnabled = 1 << 0
};

struct BonesUniform {
  constexpr static uint32_t kMaxBones = 256;
  struct Bone {
    glm::mat4 transform;
  };

  Bone bones[kMaxBones];
};

}
