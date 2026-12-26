#pragma once

#include <utility>

#include "Game.h"
#include "System.h"

namespace ailo {

// A Game made of systems bound with App::bind. They read Time and FixedTime themselves, so they don't see a dt that the
// application changed.
class SystemGame final : public Game {
public:
    struct Systems {
        SystemList start;
        SystemList update;
        SystemList fixedUpdate;
        SystemList lateUpdate;
        SystemList stop;
    };

    explicit SystemGame(Systems systems) : m_systems(std::move(systems)) {}

    void start() override { m_systems.start(); }
    void update(float) override { m_systems.update(); }
    void fixedUpdate(float) override { m_systems.fixedUpdate(); }
    void lateUpdate(float) override { m_systems.lateUpdate(); }
    void stop() override { m_systems.stop(); }

private:
    Systems m_systems;
};

}
