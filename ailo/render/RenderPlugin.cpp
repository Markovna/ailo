#include "RenderPlugin.h"

#include <algorithm>
#include <vector>

#include "DefaultAssetFactory.h"
#include "DefaultAssets.h"
#include "IndirectLight.h"
#include "Material.h"
#include "Model.h"
#include "RenderAPI.h"
#include "SceneRenderer.h"
#include "Texture.h"
#include "app/App.h"
#include "assets/AssetPlugin.h"
#include "Skybox.h"
#include "ecs/Camera.h"
#include "ecs/SceneLighting.h"
#include "ecs/Transform.h"
#include "platform/PlatformPlugin.h"
#include "render/model/ModelPackage.h"
#include "utils/Log.h"

namespace ailo {

namespace {

static_assert(sizeof(BonesUniform::Bone) == sizeof(glm::mat4));
static_assert(BonesUniform::kMaxBones == model::kMaxSkinBones);

class EntitySceneRenderer final : public SceneRenderer {
public:
    EntitySceneRenderer(Scene& scene, RenderAPI& api, Renderer& renderer, const Window& window,
                        const WindowSwapChain& swapChain)
        : m_scene(scene), m_api(api), m_renderer(renderer), m_window(window), m_swapChain(swapChain) {}

    void render() override;

private:
    void updateSkinning();

    Scene& m_scene;
    RenderAPI& m_api;
    Renderer& m_renderer;
    const Window& m_window;
    const WindowSwapChain& m_swapChain;

    std::vector<glm::mat4> m_bones;
    RenderScene m_renderScene;
};

void EntitySceneRenderer::updateSkinning() {
    for (auto&& [entity, renderable] : m_scene.view<Renderable>().each()) {
        if (!renderable.skin) continue;

        if (!renderable.boneBuffer.getHandle()) {
            renderable.boneBuffer = BufferObject(&m_api, BufferBinding::UNIFORM, sizeof(BonesUniform));
            BonesUniform identity{};
            for (auto& bone : identity.bones) {
                bone.transform = glm::mat4(1.0f);
            }
            renderable.boneBuffer.updateBuffer(&m_api, &identity, sizeof(identity));
        }

        const Skeleton* skeleton =
            m_scene.isValid(renderable.skeleton) ? m_scene.tryGet<Skeleton>(renderable.skeleton) : nullptr;
        if (!skeleton) continue;

        m_bones.resize(std::min<size_t>(renderable.skin->nodeIndices.size(), BonesUniform::kMaxBones));
        if (!computeBoneMatrices(*skeleton, *renderable.skin, m_bones)) {
            log::error("Renderable {}: its skin uses nodes the skeleton on entity {} doesn't have",
                       entt::to_integral(entity), entt::to_integral(renderable.skeleton));
        }
        renderable.boneBuffer.updateBuffer(&m_api, m_bones.data(), m_bones.size() * sizeof(glm::mat4));
    }
}

void EntitySceneRenderer::render() {
    updateSkinning();

    if (!m_window.isRenderable() || !m_swapChain.swapChain) {
        return;
    }

    const auto [width, height] = m_window.framebufferSize();
    RenderView view { .extent = glm::ivec2(width, height) };
    m_renderScene.clear();

    const SceneLighting* lighting = nullptr;
    const Skybox* skybox = nullptr;
    // Not Scene::view: a camera with the Disabled tag still renders.
    const auto cameras = m_scene.registry().view<Camera, TransformComponent>();
    if (const auto it = cameras.begin(); it != cameras.end()) {
        const Entity camera = *it;
        const Camera& cameraComponent = cameras.get<Camera>(camera);
        view.projection = cameraComponent.projection(static_cast<float>(width) / static_cast<float>(height));
        view.view = glm::inverse(cameras.get<TransformComponent>(camera).world().toMatrix());
        view.nearPlane = cameraComponent.nearPlane;
        view.farPlane = cameraComponent.farPlane;
        view.exposure = cameraComponent.exposure;
        lighting = m_scene.tryGet<SceneLighting>(camera);
        skybox = m_scene.tryGet<Skybox>(camera);
    }

    m_renderScene.extractLighting(lighting);
    m_renderScene.extractSkybox(skybox);
    m_renderScene.extractLights(m_scene);
    m_renderScene.extractObjects(m_scene);

    m_renderer.render(m_swapChain.swapChain, m_renderScene, view);
}

}

void RenderPlugin::build(App& app) {
    auto& window = app.resource<Window>();
    auto& server = app.resource<AssetServer>();

    auto& api = app.insertResource<RenderAPI>(app.tryResource<VulkanSharedContext>());
    auto& swapChain = app.insertResource<WindowSwapChain>();

    window.onSurfaceCreated([&api, &swapChain, &window] {
        swapChain.swapChain = api.createSwapChain(window.nativeWindow());
    });
    window.onSurfaceLost([&api, &swapChain] {
        swapChain.swapChain.reset();
        api.waitIdle();
    });

    // Inserted after the RenderAPI and in dependency order: storages are destroyed in reverse, dependents first.
    auto& textureStorage = addAssetType<Texture>(app);
    addAssetType<Material>(app);
    auto& meshStorage = addAssetType<Mesh>(app);
    auto& skins = addAssetType<Skin>(app);
    auto& clips = addAssetType<AnimationClip>(app);
    auto& materialInstances = addAssetType<MaterialInstance>(app);
    addAssetType<Model>(app);
    auto& indirectLights = addAssetType<IndirectLight>(app);

    server.registerLoader<Texture>(std::make_unique<TexturePackageLoader>(&api));
    server.registerLoader<Texture>(std::make_unique<TextureRawLoader>(&api));
    server.registerLoader<Material>(std::make_unique<MaterialLoader>(&api));
    server.registerLoader<MaterialInstance>(std::make_unique<MaterialInstanceLoader>(&api, &server));
    server.registerLoader<IndirectLight>(std::make_unique<IndirectLightLoader>(&api, &textureStorage));
    server.registerLoader<Model>(std::make_unique<ModelLoader>(&api, &server, ModelLoader::Storages {
        .textures = &textureStorage,
        .meshes = &meshStorage,
        .materialInstances = &materialInstances,
        .skins = &skins,
        .clips = &clips,
    }));

    auto& defaults = app.insertResource<DefaultAssets>();
    textures::createDefaultAssets(defaults, textureStorage, api);
    meshes::createDefaultAssets(defaults, meshStorage, api);

    auto& renderer = app.insertResource<Renderer>(&api, server, materialInstances, settings);
    app.insertResourceAs<SceneRenderer, EntitySceneRenderer>(app.world().scene(), api, renderer, window, swapChain);
}

}
