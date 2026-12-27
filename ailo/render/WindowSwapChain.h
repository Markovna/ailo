#pragma once

#include "RenderAPI.h"

namespace ailo {

struct WindowSwapChain {
    Unique<gpu::SwapChain> swapChain;
};

}
