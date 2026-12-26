#pragma once

namespace ailo {

class AnimationSystem {
public:
    virtual ~AnimationSystem() = default;
    virtual void update(float dt) = 0;
};

}
