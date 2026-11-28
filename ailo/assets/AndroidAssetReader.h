#pragma once

#include "AssetReader.h"

struct AAssetManager;

namespace ailo {

class AndroidAssetReader final : public AssetReader {
public:
    explicit AndroidAssetReader(AAssetManager* manager) : m_manager(manager) {}

    std::vector<std::uint8_t> read(const std::string& key) override;

private:
    AAssetManager* m_manager;
};

}
