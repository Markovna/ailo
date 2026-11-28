#pragma once

#include <filesystem>

#include "AssetReader.h"
#include "AssetServer.h"
#include "app/App.h"

namespace ailo {

// Resources: AssetServer, whose default reader is a FileAssetReader relative to root, the assets folder: plain keys
// such as "materials/pbr.mat" are relative to it. The default is the asset build's output, <build>/assets, for a
// game run from the build folder. On Android it is an AndroidAssetReader over the APK's assets instead, and root is
// unused.
// The "engine" source is a MemoryAssetReader over the assets embedded into the engine (assets/, e.g.
// "engine:/materials/lit.mat"). More readers can be registered by source name (AssetServer::registerReader) and
// are used for "<source>:/<path>" keys.
// Asset types are added by the plugins that own them through addAssetType<T>, which inserts an
// AssetStorage<T> resource; they also register the loaders (e.g. RenderPlugin registers the Texture loader).
// Assets are destroyed as soon as their last AssetPtr drops. A storage reports the assets still alive and asserts
// that it is empty when destroyed, so insert storages after the resources their assets depend on (e.g. the
// RenderAPI) and before the resources that hold AssetPtrs.
struct AssetPlugin {
    std::filesystem::path root = "assets";

    void build(App& app);
};

template<class T>
AssetStorage<T>& addAssetType(App& app) {
    auto& storage = app.insertResource<AssetStorage<T>>();
    app.resource<AssetServer>().registerStorage(&storage);
    return storage;
}

}
