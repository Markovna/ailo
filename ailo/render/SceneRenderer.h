#pragma once

#include "RenderHandles.h"

namespace ailo {

class SceneRenderer {
public:
    virtual ~SceneRenderer() = default;

    virtual void render(const RenderTargetHandle& target) = 0;
};

}
