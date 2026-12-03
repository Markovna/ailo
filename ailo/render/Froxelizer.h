#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace ailo {

struct FroxelSettings {
  float zLightNear = 5.0f;
  float zLightFar = 100.0f;
  bool visualize = false;
};

struct FroxelLight {
  glm::vec4 sphere; // world-space bounding sphere: xyz center, w radius
  glm::vec3 position;
  glm::vec3 direction;
  float invSin = std::numeric_limits<float>::infinity();
  float cosSquared = 0.0f;
};

struct FroxelParams {
  glm::vec4 zParams; // x: 1 / zLightFar, y: 1 / log2 slice spacing, z: slice count
  glm::uvec4 fParams; // x: 1, y: count x, z: count x * count y, w: froxel size in pixels
};

class Froxelizer {
public:
  static constexpr uint32_t kSliceCount = 16;
  static constexpr uint32_t kMaxFroxelCount = 4096;
  static constexpr uint32_t kRecordBufferSize = 16384;
  static constexpr uint32_t kMaxLightCount = 256;

  bool prepare(glm::uvec2 viewport, const glm::mat4& projection, const FroxelSettings& settings);
  void froxelize(std::span<const FroxelLight> lights, const glm::mat4& view);

  FroxelParams params() const;

  std::span<const uint32_t> froxelBuffer() const { return { m_froxels.data(), m_froxelCount }; }
  std::span<const uint8_t> recordBuffer() const { return { m_records.data(), m_recordCount }; }

private:
  using LightMask = std::array<uint64_t, kMaxLightCount / 64>;

  uint32_t froxelIndex(glm::uvec3 froxel) const { return froxel.x + froxel.y * m_count.x + froxel.z * m_count.x * m_count.y; }

  void computeLayout(glm::uvec2 viewport);
  void computeSlices(const glm::mat4& projection, const FroxelSettings& settings);
  void computePlanes(const glm::mat4& projection);
  void computeBoundingSpheres(const glm::mat4& projection);
  void assignRecords(uint32_t lightCount);

  glm::uvec2 m_viewport {};
  glm::mat4 m_projection {};
  FroxelSettings m_settings {};
  bool m_valid = false;

  glm::uvec3 m_count {};
  uint32_t m_froxelCount = 0;
  uint32_t m_froxelSize = 0;
  float m_near = 0.0f;
  float m_zLightNear = 0.0f;
  float m_zLightFar = 0.0f;
  float m_linearizer = 1.0f;

  // View depth where each slice starts; slice 0 starts at the camera.
  std::array<float, kSliceCount> m_sliceStart {};
  // View-space planes at the tile column and row boundaries, positive towards higher indices.
  std::vector<glm::vec4> m_planesX;
  std::vector<glm::vec4> m_planesY;
  std::vector<glm::vec4> m_boundingSpheres;

  std::vector<LightMask> m_masks;
  std::array<uint32_t, kMaxFroxelCount> m_froxels {};
  std::array<uint8_t, kRecordBufferSize> m_records {};
  uint32_t m_recordCount = 0;
};

}
