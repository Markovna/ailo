#include "Main.h"

#include "utils/Tracing.h"

#if defined(__ANDROID__)

#include <android_native_app_glue.h>

namespace ailo {

namespace {

android_app* g_app = nullptr;

}

android_app* androidApp() {
    return g_app;
}

}

extern "C" void android_main(android_app* app) {
    ailo::g_app = app;

#if defined(AILO_TRACING_ENABLED)
    ailo::tracing::initialize();
#endif

    char name[] = "ailo";
    char* argv[] = { name, nullptr };
    ailoMain(1, argv);

    // The game may return while the activity lives on: finish it, then wait for the destroy, since the glue expects
    // android_main to return only after destroyRequested is set.
    if (!app->destroyRequested) {
        ANativeActivity_finish(app->activity);
        while (!app->destroyRequested) {
            android_poll_source* source = nullptr;
            if (ALooper_pollOnce(-1, nullptr, nullptr, reinterpret_cast<void**>(&source)) >= 0 && source) {
                source->process(app, source);
            }
        }
    }

    ailo::g_app = nullptr;
}

#else

int main(int argc, char** argv) {
#if defined(AILO_TRACING_ENABLED)
    ailo::tracing::initialize();
#endif
    return ailoMain(argc, argv);
}

#endif
