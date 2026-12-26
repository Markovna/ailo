#pragma once

namespace ailo {

class Game {
public:
    virtual ~Game() = default;

    // Once, before the first frame.
    virtual void start() {}
    // Once per frame, after the input is processed and before the fixed steps. UI can be drawn here.
    virtual void update(float) {}
    // Once per fixed step, zero or more times per frame.
    virtual void fixedUpdate(float) {}
    // Once per frame, after everything else that moves entities and before rendering. UI can be drawn here.
    virtual void lateUpdate(float) {}
    // Once, after the last frame, while the scene is still alive.
    virtual void stop() {}
};

}
