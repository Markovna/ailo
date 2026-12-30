#include "Froxelizer.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>

#include "utils/Tracing.h"

namespace ailo {

static_assert(Froxelizer::kMaxFroxelCount == 4096 && Froxelizer::kRecordBufferSize == 16384,
              "must match FROXEL_BUFFER_ENTRY_COUNT and FROXEL_RECORD_BUFFER_SIZE in common_uniforms.glsl");

namespace {

uint32_t roundTo8(uint32_t v) {
  return (v + 7u) & ~7u;
}

glm::vec4 row(const glm::mat4& m, int i) {
  return { m[0][i], m[1][i], m[2][i], m[3][i] };
}

glm::vec4 normalizePlane(const glm::vec4& plane) {
  return plane / glm::length(glm::vec3(plane));
}

float distance(const glm::vec4& plane, const glm::vec3& p) {
  return glm::dot(glm::vec3(plane), p) + plane.w;
}

// Conservative sphere vs infinite cone test: the cone apex is pulled back so the cone grows by the sphere radius.
bool sphereConeIntersection(const glm::vec4& sphere, const glm::vec3& apex, const glm::vec3& axis,
                            float invSin, float cosSquared) {
  const glm::vec3 u = apex - (sphere.w * invSin) * axis;
  const glm::vec3 d = glm::vec3(sphere) - u;
  const float e = glm::dot(axis, d);
  return e > 0.0f && e * e >= glm::dot(d, d) * cosSquared;
}

bool isEmpty(const std::array<uint64_t, Froxelizer::kMaxLightCount / 64>& mask) {
  return std::ranges::all_of(mask, [](uint64_t word) { return word == 0; });
}

}

bool Froxelizer::prepare(glm::uvec2 viewport, const glm::mat4& projection, const FroxelSettings& settings) {
  if (m_valid && viewport == m_viewport && projection == m_projection &&
      settings.zLightNear == m_settings.zLightNear && settings.zLightFar == m_settings.zLightFar) {
    return false;
  }

  m_viewport = viewport;
  m_projection = projection;
  m_settings = settings;
  m_valid = viewport.x > 0 && viewport.y > 0;
  if (!m_valid) {
    m_count = {};
    m_froxelCount = 0;
    return true;
  }

  computeLayout(viewport);
  computeSlices(projection, settings);
  computePlanes(projection);
  computeBoundingSpheres(projection);
  m_masks.resize(m_froxelCount);
  return true;
}

void Froxelizer::computeLayout(glm::uvec2 viewport) {
  const float width = static_cast<float>(std::max(16u, viewport.x));
  const float height = static_cast<float>(std::max(16u, viewport.y));
  const float tileCount = static_cast<float>(kMaxFroxelCount / kSliceCount);

  const auto countX = std::max(1u, static_cast<uint32_t>(std::sqrt(tileCount * width / height)));
  const auto countY = std::max(1u, static_cast<uint32_t>(std::sqrt(tileCount * height / width)));
  const auto sizeX = static_cast<uint32_t>(std::ceil(width / static_cast<float>(countX)));
  const auto sizeY = static_cast<uint32_t>(std::ceil(height / static_cast<float>(countY)));
  // Square tiles, a multiple of 8 pixels, at least as large as both fits so the counts can only shrink.
  m_froxelSize = roundTo8(std::max(sizeX, sizeY));

  m_count.x = static_cast<uint32_t>(std::ceil(width / static_cast<float>(m_froxelSize)));
  m_count.y = static_cast<uint32_t>(std::ceil(height / static_cast<float>(m_froxelSize)));
  m_count.z = kSliceCount;
  m_froxelCount = m_count.x * m_count.y * m_count.z;
  assert(m_froxelCount <= kMaxFroxelCount);
}

void Froxelizer::computeSlices(const glm::mat4& projection, const FroxelSettings& settings) {
  const glm::mat4 inverseProjection = glm::inverse(projection);
  const auto depthAtNdc = [&](float z) {
    const glm::vec4 p = inverseProjection * glm::vec4(0.0f, 0.0f, z, 1.0f);
    return -p.z / p.w;
  };

  m_near = depthAtNdc(0.0f);
  float zFar = settings.zLightFar;
  if (const float cameraFar = depthAtNdc(1.0f); std::isfinite(cameraFar) && cameraFar > m_near) {
    zFar = std::min(zFar, cameraFar);
  }
  m_zLightNear = std::max(settings.zLightNear, m_near);
  m_zLightFar = std::max(zFar, m_zLightNear * 2.0f);
  m_linearizer = std::log2(m_zLightFar / m_zLightNear) / static_cast<float>(kSliceCount - 1);

  m_sliceStart[0] = 0.0f;
  for (uint32_t i = 1; i < kSliceCount; i++) {
    m_sliceStart[i] = m_zLightFar * std::exp2((static_cast<float>(i) - static_cast<float>(kSliceCount)) * m_linearizer);
  }
}

void Froxelizer::computePlanes(const glm::mat4& projection) {
  const glm::vec4 rowX = row(projection, 0);
  const glm::vec4 rowY = row(projection, 1);
  const glm::vec4 rowW = row(projection, 3);
  const float tileWidth = 2.0f * static_cast<float>(m_froxelSize) / static_cast<float>(m_viewport.x);
  const float tileHeight = 2.0f * static_cast<float>(m_froxelSize) / static_cast<float>(m_viewport.y);

  m_planesX.resize(m_count.x + 1);
  for (uint32_t i = 0; i <= m_count.x; i++) {
    m_planesX[i] = normalizePlane(rowX - (static_cast<float>(i) * tileWidth - 1.0f) * rowW);
  }
  m_planesY.resize(m_count.y + 1);
  for (uint32_t i = 0; i <= m_count.y; i++) {
    m_planesY[i] = normalizePlane(rowY - (static_cast<float>(i) * tileHeight - 1.0f) * rowW);
  }
}

void Froxelizer::computeBoundingSpheres(const glm::mat4& projection) {
  const glm::mat4 inverseProjection = glm::inverse(projection);
  const auto ndcDepth = [&](float depth) {
    const glm::vec4 clip = projection * glm::vec4(0.0f, 0.0f, -depth, 1.0f);
    return clip.z / clip.w;
  };
  const auto unproject = [&](float x, float y, float z) {
    const glm::vec4 p = inverseProjection * glm::vec4(x, y, z, 1.0f);
    return glm::vec3(p) / p.w;
  };
  const float tileWidth = 2.0f * static_cast<float>(m_froxelSize) / static_cast<float>(m_viewport.x);
  const float tileHeight = 2.0f * static_cast<float>(m_froxelSize) / static_cast<float>(m_viewport.y);

  m_boundingSpheres.resize(m_count.x * m_count.y * (m_count.z - 1));
  for (uint32_t iz = 0; iz + 1 < m_count.z; iz++) {
    const float z0 = ndcDepth(std::max(m_sliceStart[iz], m_near));
    const float z1 = ndcDepth(m_sliceStart[iz + 1]);
    for (uint32_t iy = 0; iy < m_count.y; iy++) {
      const float y0 = static_cast<float>(iy) * tileHeight - 1.0f;
      const float y1 = y0 + tileHeight;
      for (uint32_t ix = 0; ix < m_count.x; ix++) {
        const float x0 = static_cast<float>(ix) * tileWidth - 1.0f;
        const float x1 = x0 + tileWidth;
        const std::array corners {
          unproject(x0, y0, z0), unproject(x1, y0, z0), unproject(x0, y1, z0), unproject(x1, y1, z0),
          unproject(x0, y0, z1), unproject(x1, y0, z1), unproject(x0, y1, z1), unproject(x1, y1, z1),
        };
        glm::vec3 center(0.0f);
        for (const glm::vec3& corner : corners) center += corner;
        center /= static_cast<float>(corners.size());
        float radiusSquared = 0.0f;
        for (const glm::vec3& corner : corners) {
          radiusSquared = std::max(radiusSquared, glm::dot(corner - center, corner - center));
        }
        m_boundingSpheres[froxelIndex({ ix, iy, iz })] = glm::vec4(center, std::sqrt(radiusSquared));
      }
    }
  }
}

void Froxelizer::froxelize(std::span<const FroxelLight> lights, const glm::mat4& view) {
  AILO_TRACING(AILO_TRACING_CATEGORY_RENDER);

  if (!m_valid) {
    m_recordCount = 0;
    return;
  }

  std::ranges::fill(m_masks, LightMask {});
  const auto lightCount = static_cast<uint32_t>(std::min<size_t>(lights.size(), kMaxLightCount));
  const glm::mat3 viewRotation(view);
  const uint32_t lastSlice = m_count.z - 1;

  for (uint32_t light = 0; light < lightCount; light++) {
    const FroxelLight& input = lights[light];
    const glm::vec3 center = glm::vec3(view * glm::vec4(glm::vec3(input.sphere), 1.0f));
    const float radius = input.sphere.w;
    const float depth = -center.z;
    if (depth + radius < m_near) continue;

    // Slice 0 reaches back to the camera and the last slice is unbounded, matching the shader's clamp.
    uint32_t z0 = 0;
    while (z0 < lastSlice && m_sliceStart[z0 + 1] < depth - radius) z0++;
    uint32_t z1 = z0;
    while (z1 < lastSlice && m_sliceStart[z1 + 1] <= depth + radius) z1++;

    const auto tileRange = [&](const std::vector<glm::vec4>& planes, uint32_t count, uint32_t& first, uint32_t& last) {
      first = count;
      last = 0;
      for (uint32_t i = 0; i < count; i++) {
        if (distance(planes[i], center) >= -radius && distance(planes[i + 1], center) <= radius) {
          first = std::min(first, i);
          last = i;
        }
      }
      return first <= last;
    };
    uint32_t x0, x1, y0, y1;
    if (!tileRange(m_planesX, m_count.x, x0, x1) || !tileRange(m_planesY, m_count.y, y0, y1)) continue;

    const bool spot = std::isfinite(input.invSin);
    const glm::vec3 apex = glm::vec3(view * glm::vec4(input.position, 1.0f));
    const glm::vec3 axis = viewRotation * input.direction;
    const uint64_t bit = 1ull << (light % 64);
    const uint32_t word = light / 64;

    for (uint32_t iz = z0; iz <= z1; iz++) {
      for (uint32_t iy = y0; iy <= y1; iy++) {
        for (uint32_t ix = x0; ix <= x1; ix++) {
          const uint32_t index = froxelIndex({ ix, iy, iz });
          if (iz != lastSlice) {
            const glm::vec4& bounds = m_boundingSpheres[index];
            const glm::vec3 offset = glm::vec3(bounds) - center;
            const float reach = bounds.w + radius;
            if (glm::dot(offset, offset) > reach * reach) continue;
            if (spot && !sphereConeIntersection(bounds, apex, axis, input.invSin, input.cosSquared)) continue;
          }
          m_masks[index][word] |= bit;
        }
      }
    }
  }

  assignRecords(lightCount);
}

void Froxelizer::assignRecords(uint32_t lightCount) {
  const auto writeLights = [&](const LightMask& mask, uint32_t offset) {
    for (uint32_t word = 0; word < mask.size(); word++) {
      for (uint64_t bits = mask[word]; bits != 0; bits &= bits - 1) {
        m_records[offset++] = static_cast<uint8_t>(word * 64 + std::countr_zero(bits));
      }
    }
    return offset;
  };

  LightMask all {};
  for (const LightMask& mask : m_masks) {
    for (size_t word = 0; word < all.size(); word++) all[word] |= mask[word];
  }
  const uint32_t allCount = writeLights(all, 0);
  assert(allCount <= lightCount);
  uint32_t offset = allCount;

  for (uint32_t i = 0; i < m_froxelCount; i++) {
    const LightMask& mask = m_masks[i];
    if (isEmpty(mask)) {
      m_froxels[i] = 0;
    } else if (i > 0 && mask == m_masks[i - 1]) {
      m_froxels[i] = m_froxels[i - 1];
    } else if (i >= m_count.x && mask == m_masks[i - m_count.x]) {
      m_froxels[i] = m_froxels[i - m_count.x];
    } else {
      uint32_t count = 0;
      for (const uint64_t word : mask) count += static_cast<uint32_t>(std::popcount(word));
      if (offset + count > kRecordBufferSize) {
        m_froxels[i] = allCount;
      } else {
        writeLights(mask, offset);
        m_froxels[i] = (offset << 16) | count;
        offset += count;
      }
    }
  }
  m_recordCount = offset;
}

FroxelParams Froxelizer::params() const {
  return {
    .zParams = { 1.0f / m_zLightFar, 1.0f / m_linearizer, static_cast<float>(kSliceCount), 0.0f },
    .fParams = { 1u, m_count.x, m_count.x * m_count.y, m_froxelSize },
  };
}

}
