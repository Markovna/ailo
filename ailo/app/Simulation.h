#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "System.h"

namespace ailo {

enum class Stage : uint8_t {
    Startup,      // once, before the first frame
    Update,
    FixedUpdate,  // once per fixed step, zero or more times per frame
    LateUpdate,   // once per frame, after everything else that moves entities and before rendering
    Shutdown,     // once, after the last frame, while the scene is still alive; runs in reverse registration order

    Count
};

class Simulation {
public:
    Simulation() = default;

    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;

    template<typename F>
    Simulation& addSystem(World& world, Stage stage, F&& f, std::string_view name = {}) {
        if (m_running) {
            throw std::logic_error("Simulation::addSystem called while a stage is running");
        }
        systems(stage).push_back(bindSystem(world, std::forward<F>(f), name));
        return *this;
    }

    void run(Stage stage);

    void clear();

private:
    std::vector<System>& systems(Stage stage) { return m_systems[static_cast<std::size_t>(stage)]; }

    std::array<std::vector<System>, static_cast<std::size_t>(Stage::Count)> m_systems;
    bool m_running = false;
};

}
