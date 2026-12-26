#include "App.h"

#include <format>
#include <stdexcept>

#include "Application.h"
#include "utils/Tracing.h"
#include "utils/Utils.h"

namespace ailo {

void throwMissingSystemParam(std::string_view systemName, std::string_view typeName) {
    throw std::runtime_error(std::format(
        "system '{}' needs resource '{}' (is a plugin not added, or added in the wrong order?)", systemName, typeName));
}

App::App() {
    m_world.insertResource<AppControl>();
    m_world.insertResource<FixedTime>();
    m_world.insertResource(Tick { .current = 0 });
}

void App::run() {
    auto* application = m_world.tryResource<Application>();
    if (!application) {
        throw std::logic_error("App::run needs an Application");
    }

    m_running = true;
    auto runningGuard = utils::scope_exit {[&] { m_running = false; }};

    auto& control = m_world.resource<AppControl>();
    auto& tick = m_world.resource<Tick>();
    application->start();
    while (!control.exitRequested && application->tick()) {
        tick.current++;
        AILO_TRACING_FRAME();
    }
    application->stop();
}

}
