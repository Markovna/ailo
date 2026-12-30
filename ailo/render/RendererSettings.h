#pragma once

#include <cstdint>

#include "Color.h"
#include "Froxelizer.h"
#include "ShadowMapManager.h"

namespace ailo {

struct RendererSettings {
  // Resolution of one cascade; the atlas is kShadowAtlasTiles times larger on each side.
  uint32_t shadowMapSize = 1024;
  uint8_t msaaSamples = 1;
  ShadowSettings shadows;
  FroxelSettings froxels;
  Color clearColor { 0.1f, 0.1f, 0.3f, 1.0f };
};

}
