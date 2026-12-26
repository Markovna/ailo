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

// When an Application should run the systems of each stage. Nothing checks that it does: the systems of a stage that a
// flow leaves out are never called.
enum class Stage : uint8_t {
    Startup,      // once, before the first frame
    Update,       // once per frame, after time and input were updated and before the fixed steps; UI can be drawn here
    FixedUpdate,  // once per fixed step, zero or more times per frame
    LateUpdate,   // once per frame, after everything else that moves entities and before rendering; UI can be drawn here
    Shutdown,     // once, after the last frame, while the scene is still alive; runs in REVERSE registration order
    Count
};

// The systems of the game and of the plugins that extend it. Always present in the world.
// Parts of the engine that a flow has to order, such as physics and rendering, are interfaces that it calls instead.
class Simulation {
public:
    // The world must outlive the simulation. It is only used to bind systems.
    explicit Simulation(World& world) : m_world(world) {}

    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;

    // Systems of a stage run in the order they were added. Binds f now, so the resources it needs must already be
    // inserted: see App::bind.
    template<typename F>
    Simulation& addSystem(Stage stage, F&& f, std::string_view name = {}) {
        if (m_running) {
            throw std::logic_error("Simulation::addSystem called while a stage is running");
        }
        systems(stage).push_back(bindSystem(m_world, std::forward<F>(f), name));
        return *this;
    }

    void run(Stage stage);

    // Destroys the systems and their state.
    void clear();

private:
    std::vector<BoundSystem>& systems(Stage stage) { return m_systems[static_cast<std::size_t>(stage)]; }

    World& m_world;
    std::array<std::vector<BoundSystem>, static_cast<std::size_t>(Stage::Count)> m_systems;
    bool m_running = false;
};

}
