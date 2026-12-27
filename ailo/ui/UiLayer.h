#pragma once

#include "render/RenderHandles.h"

namespace ailo {

class UiLayer {
public:
    virtual ~UiLayer() = default;

    virtual void beginFrame(float dt) = 0;
    virtual void render(const RenderTargetHandle& target) = 0;
    virtual void endFrame() = 0;
};

}
