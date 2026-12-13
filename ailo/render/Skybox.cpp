#include "Skybox.h"

#include "DefaultAssetFactory.h"
#include "Material.h"

namespace ailo {

Skybox::Skybox(AssetServer& server, RenderAPI& api, AssetStorage<MaterialInstance>& materialInstances,
               AssetPtr<Texture> cubemap)
    : m_material(MaterialInstance::create(materialInstances, server, api, server.load<Material>(materials::kSkybox))),
      m_mesh(server.load<Mesh>(meshes::kFullScreenTriangle)) {
    setCubemap(std::move(cubemap));
}

void Skybox::setCubemap(AssetPtr<Texture> cubemap) {
    m_cubemap = std::move(cubemap);
    if (m_material) {
        m_material->setParameter("skybox", m_cubemap, SamplerParams {});
    }
}

}
