#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "RenderPrimitive.h"
#include "assets/AssetServer.h"

namespace ailo {

class DescriptorSet;
class MaterialInstance;
class Texture;
struct IndirectLight;
struct Mesh;

struct RenderView {
  // Rendering resolution. May differ from the swapchain's, to which the result is scaled.
  glm::ivec2 extent = glm::ivec2(0);
  glm::mat4 projection = glm::mat4(1.0f);
  glm::mat4 view = glm::mat4(1.0f);
  float nearPlane = 0.1f;
  float farPlane = 1000.0f;
  float exposure = 1.0f;
  // Where the final image goes. Left empty, the swapchain's current image is used; a headless swapchain needs one.
  RenderTargetHandle renderTarget {};
};

struct RenderSun {
  // The direction the light travels.
  glm::vec3 direction = glm::vec3(0.0f, 1.0f, 0.0f);
  glm::vec3 color = glm::vec3(1.0f);
  float intensity = 1.0f;
};

struct RenderEnvironment {
  const IndirectLight* indirectLight = nullptr;
  float iblIntensity = 1.0f;
  // Null draws no sky.
  const AssetPtr<Texture>* skybox = nullptr;
};

struct RenderLight {
  enum class Type : uint8_t { Point, Spot };

  Type type = Type::Point;
  glm::vec3 position = glm::vec3(0.0f);
  // Spot only.
  glm::vec3 direction = glm::vec3(0.0f, 0.0f, -1.0f);
  glm::vec3 color = glm::vec3(1.0f);
  float intensity = 1.0f;
  float radius = 1.0f;
  // Spot only, half-angles in radians.
  float innerAngle = 0.0f;
  float outerAngle = 0.0f;
};

struct RenderObject {
  glm::mat4 model = glm::mat4(1.0f);
  const Mesh* mesh = nullptr;
  // One per mesh face; may hold empty entries.
  std::span<const AssetPtr<MaterialInstance>> materials;
  bool castShadows = true;
  bool receiveShadows = true;
  // Skinned objects only. Both live in the Renderable until the bone matrices get a renderer-owned buffer.
  BufferHandle boneBuffer {};
  DescriptorSet* boneDescriptorSet = nullptr;
  // For log messages.
  uint32_t debugId = 0;

  bool skinned() const { return boneDescriptorSet != nullptr; }
};

// What the Renderer draws in one frame, extracted from the ECS. The pointers and spans refer to ECS components and
// assets, so it is only valid until the scene changes: fill it and render it in the same system.
struct RenderScene {
  RenderView view;
  RenderSun sun;
  RenderEnvironment environment;
  std::vector<RenderLight> lights;
  std::vector<RenderObject> objects;

  // Keeps the vectors' capacity.
  void clear() {
    view = {};
    sun = {};
    environment = {};
    lights.clear();
    objects.clear();
  }
};

}
