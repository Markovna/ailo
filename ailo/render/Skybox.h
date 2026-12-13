#pragma once

#include "MaterialInstance.h"
#include "Mesh.h"
#include "Texture.h"

namespace ailo {

struct Skybox {
    AssetPtr<Texture> cubemap;

    // Created lazily by RenderPlugin, which also keeps the material's cubemap in step with cubemap.
    AssetPtr<MaterialInstance> material;
    AssetPtr<Mesh> mesh;
    const Texture* boundCubemap = nullptr;
};

}
