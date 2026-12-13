#pragma once

#include "MaterialInstance.h"
#include "Mesh.h"
#include "Texture.h"

namespace ailo {

class RenderAPI;

class Skybox {
public:
    Skybox(AssetServer& server, RenderAPI& api, AssetStorage<MaterialInstance>& materialInstances,
           AssetPtr<Texture> cubemap);

    const AssetPtr<Texture>& cubemap() const { return m_cubemap; }
    void setCubemap(AssetPtr<Texture> cubemap);

    const AssetPtr<MaterialInstance>& material() const { return m_material; }
    const AssetPtr<Mesh>& mesh() const { return m_mesh; }

private:
    AssetPtr<Texture> m_cubemap;
    AssetPtr<MaterialInstance> m_material;
    AssetPtr<Mesh> m_mesh;
};

}
