#include "AssetPlugin.h"

#include "MemoryAssetReader.h"
#include "embedded/materials.h"

#if defined(__ANDROID__)
#include <android_native_app_glue.h>

#include "AndroidAssetReader.h"
#include "app/Main.h"
#endif

namespace ailo {

namespace {

std::unique_ptr<AssetReader> createDefaultReader([[maybe_unused]] const std::filesystem::path& root) {
#if defined(__ANDROID__)
    return std::make_unique<AndroidAssetReader>(androidApp()->activity->assetManager);
#else
    return std::make_unique<FileAssetReader>(root);
#endif
}

}

void AssetPlugin::build(App& app) {
    auto& server = app.insertResource<AssetServer>(createDefaultReader(root));
    server.registerReader("engine", std::make_unique<MemoryAssetReader>(MemoryAssetReader {
        { "materials/lit.mat", embedded::materials::kMaterialsLit },
        { "materials/lit_double_sided.mat", embedded::materials::kMaterialsLitDoubleSided },
        { "materials/lit_masked.mat", embedded::materials::kMaterialsLitMasked },
        { "materials/lit_transparent.mat", embedded::materials::kMaterialsLitTransparent },
        { "materials/skybox.mat", embedded::materials::kMaterialsSkybox },
        { "materials/tonemap.mat", embedded::materials::kMaterialsTonemap },
    }));
}

}
