plugins {
    id("com.android.application")
}

// The engine's CMake build runs the asset tools, which have to be built for the host first (BUILDING.md).
val hostToolsDir: String = providers.gradleProperty("ailo.hostToolsDir")
    .getOrElse(rootProject.file("../cmake-build-release/asset_tools").canonicalPath)

android {
    namespace = "com.ailo.sandbox"
    compileSdk = 36
    ndkVersion = "30.0.16248370"

    defaultConfig {
        applicationId = "com.ailo.sandbox"
        minSdk = 26
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"

        ndk {
            abiFilters += "arm64-v8a"
        }

        externalNativeBuild {
            cmake {
                arguments += "-DAILO_HOST_TOOLS_DIR=$hostToolsDir"
                targets += "sandbox"
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
        }
    }
}
