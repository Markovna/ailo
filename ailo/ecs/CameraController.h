#pragma once

namespace ailo {

class CameraController {
public:
    virtual ~CameraController() = default;

    // Moves the cameras by this frame's input. After EventLoop::processInput, and after UiLayer::beginFrame, which
    // decides whether the UI takes that input.
    virtual void update(float dt) = 0;
};

}
