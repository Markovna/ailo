#pragma once

int ailoMain(int argc, char** argv);

#if defined(__ANDROID__)
struct android_app;

namespace ailo {

android_app* androidApp();

}
#endif
