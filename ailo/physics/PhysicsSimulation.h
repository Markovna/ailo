#pragma once

namespace ailo {

class PhysicsSimulation {
public:
    virtual ~PhysicsSimulation() = default;

    // Once per fixed step, always with the same dt.
    virtual void step(float dt) = 0;
    // Writes poses between the last two steps into the scene. Once per frame, after the fixed steps.
    virtual void interpolate(float alpha) = 0;
};

}
