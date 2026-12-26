#include "Simulation.h"

#include <ranges>

#include "utils/Utils.h"

namespace ailo {

void Simulation::run(Stage stage) {
    const bool wasRunning = std::exchange(m_running, true);
    auto runningGuard = utils::scope_exit {[&] { m_running = wasRunning; }};

    if (stage == Stage::Shutdown) {
        for (auto& system : systems(stage) | std::views::reverse) {
            system();
        }
        return;
    }
    for (auto& system : systems(stage)) {
        system();
    }
}

void Simulation::clear() {
    for (auto& systems : m_systems) {
        systems.clear();
    }
}

}
