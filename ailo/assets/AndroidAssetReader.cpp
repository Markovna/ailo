#include "AndroidAssetReader.h"

#include <stdexcept>

#include <android/asset_manager.h>

namespace ailo {

std::vector<std::uint8_t> AndroidAssetReader::read(const std::string& key) {
    AAsset* asset = AAssetManager_open(m_manager, key.c_str(), AASSET_MODE_BUFFER);
    if (!asset) {
        throw std::runtime_error("cannot read asset '" + key + "'");
    }

    std::vector<std::uint8_t> data(static_cast<size_t>(AAsset_getLength64(asset)));
    const int read = data.empty() ? 0 : AAsset_read(asset, data.data(), data.size());
    AAsset_close(asset);
    if (read != static_cast<int>(data.size())) {
        throw std::runtime_error("cannot read asset '" + key + "'");
    }
    return data;
}

}
