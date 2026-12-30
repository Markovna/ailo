#pragma once

#include <cstdint>

namespace ailo {

static constexpr uint8_t kMaxColorAttachments = 8u;


static constexpr uint32_t kLightUniformArraySize = 256u;

// Cascades share one shadow map atlas of kShadowAtlasTiles x kShadowAtlasTiles tiles.
static constexpr uint8_t kMaxShadowCascades = 4;
static constexpr uint32_t kShadowAtlasTiles = 2;
static_assert(kMaxShadowCascades <= kShadowAtlasTiles * kShadowAtlasTiles);

static constexpr uint8_t kDefaultPriority = 4;
static constexpr uint8_t kLowestPriority = 7;
}
