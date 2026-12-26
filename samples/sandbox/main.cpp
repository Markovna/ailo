#include "app/App.h"
#include "app/DefaultApplication.h"
#include "app/Main.h"
#include "assets/AssetPlugin.h"
#include "ecs/AnimationPlugin.h"
#include "physics/PhysicsPlugin.h"
#include "platform/PlatformPlugin.h"
#include "render/RenderPlugin.h"
#include "SandboxPlugin.h"
#include "ui/ImGuiPlugin.h"
#include "utils/Log.h"
#include "ui/OrbitCameraPlugin.h"

#include <stdexcept>

int ailoMain(int, char**) {
    using namespace ailo;

    try {
        App()
            .addPlugin(PlatformPlugin { .window = { .title = "Ailo", .width = 2400, .height = 1400 } })
            .addPlugin(AssetPlugin {})
            .addPlugin(RenderPlugin { .settings = { .shadowMapSize = 1024, .msaaSamples = 4 } })
            .addPlugin(ImGuiPlugin {})
            .addPlugin(AnimationPlugin {})
            .addPlugin(PhysicsPlugin {})
            .addPlugin(OrbitCameraPlugin {})
            .addPlugin(SandboxPlugin {})
            .addPlugin(DefaultApplicationPlugin {})
            .run();
    } catch (const std::exception& e) {
        log::error("{}", e.what());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
