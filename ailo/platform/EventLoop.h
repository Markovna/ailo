#pragma once

namespace ailo {

class EventLoop {
public:
    virtual ~EventLoop() = default;

    virtual void pump() = 0;
    // Blocks until there are events, then pumps them.
    virtual void wait() = 0;
    virtual void processInput() = 0;

    virtual bool canRender() const = 0;
    virtual bool shouldClose() const = 0;
    // In seconds, monotonic.
    virtual double now() const = 0;
};

}
