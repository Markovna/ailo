#pragma once

namespace ailo {

// Owns the main loop body. Exactly one is inserted, as a resource, by a plugin.
class Application {
public:
    virtual ~Application() = default;

    // Once, before the first tick.
    virtual void start() {}
    // One frame. Returns false to end the app.
    virtual bool tick() = 0;
    // Once, after the last tick, while the scene is still alive. Not called when start or tick throws.
    virtual void stop() {}
};

}
