#include "RenderPlugin.h"

#include <algorithm>
#include <vector>

#include "DefaultAssetFactory.h"
#include "DefaultAssets.h"
#include "IndirectLight.h"
#include "Material.h"
#include "Model.h"
#include "RenderAPI.h"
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

struct SkinningScratch {
    std::vector<glm::mat4> bones;
};

struct RenderFrame {
    RenderScene scene;
    RenderView view;
};

// In the Render stage so that it sees the poses every PostUpdate system wrote, whatever the plugin order.
void updateSkinning(Scene& scene, RenderAPI& api, Query<Renderable, Exclude<Disabled>> renderables,
                    Local<SkinningScratch> scratch) {
    for (auto&& [entity, renderable] : renderables.each()) {
        if (!renderable.skin) continue;

        if (!renderable.boneBuffer.getHandle()) {
            renderable.boneBuffer = BufferObject(&api, BufferBinding::UNIFORM, sizeof(BonesUniform));
            BonesUniform identity{};
            for (auto& bone : identity.bones) {
                bone.transform = glm::mat4(1.0f);
            }
            renderable.boneBuffer.updateBuffer(&api, &identity, sizeof(identity));
        }

        const Skeleton* skeleton = scene.isValid(renderable.skeleton) ? scene.tryGet<Skeleton>(renderable.skeleton) : nullptr;
        if (!skeleton) continue;

        scratch->bones.resize(std::min<size_t>(renderable.skin->nodeIndices.size(), BonesUniform::kMaxBones));
        if (!computeBoneMatrices(*skeleton, *renderable.skin, scratch->bones)) {
            log::error("Renderable {}: its skin uses nodes the skeleton on entity {} doesn't have",
                       entt::to_integral(entity), entt::to_integral(renderable.skeleton));
        }
        renderable.boneBuffer.updateBuffer(&api, scratch->bones.data(), scratch->bones.size() * sizeof(glm::mat4));
    }
}

void updateSkyboxes(AssetServer& server, RenderAPI& api, AssetStorage<MaterialInstance>& materialInstances,
                    Query<Skybox> skyboxes) {
    for (auto&& [entity, skybox] : skyboxes.each()) {
        if (!skybox.cubemap) continue;

        if (!skybox.material) {
            skybox.material = MaterialInstance::create(materialInstances, server, api, server.load<Material>(materials::kSkybox));
            skybox.mesh = server.load<Mesh>(meshes::kFullScreenTriangle);
            skybox.boundCubemap = nullptr;
        }
        if (skybox.boundCubemap != skybox.cubemap.get()) {
            skybox.material->setParameter("skybox", skybox.cubemap, SamplerParams {});
            skybox.boundCubemap = skybox.cubemap.get();
        }
    }
}

void render(Renderer& renderer, Scene& scene, Query<Camera, TransformComponent> cameras, const Window& window,
            WindowSwapChain& swapChain, Local<RenderFrame> frame) {
    if (!window.isRenderable() || !swapChain.swapChain) {
        return;
    }

    const auto [width, height] = window.framebufferSize();
    const glm::ivec2 extent(width, height);
    RenderScene& renderScene = frame->scene;
    RenderView& view = frame->view;
    renderScene.clear();

    const SceneLighting* lighting = nullptr;
    const Skybox* skybox = nullptr;
    if (const auto it = cameras.begin(); it != cameras.end()) {
        const Entity camera = *it;
        const Camera& cameraComponent = cameras.get<Camera>(camera);
        view = {
            .extent = extent,
            .projection = cameraComponent.projection(static_cast<float>(width) / static_cast<float>(height)),
            .view = glm::inverse(cameras.get<TransformComponent>(camera).world().toMatrix()),
            .nearPlane = cameraComponent.nearPlane,
            .farPlane = cameraComponent.farPlane,
            .exposure = cameraComponent.exposure,
        };
        lighting = scene.tryGet<SceneLighting>(camera);
        skybox = scene.tryGet<Skybox>(camera);
    } else {
        view = { .extent = extent };
    }

    renderScene.extractLighting(lighting);
    renderScene.extractSkybox(skybox);
    renderScene.extractLights(scene);
    renderScene.extractObjects(scene);

    renderer.render(swapChain.swapChain, frame->scene, frame->view);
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

    app.insertResource<Renderer>(&api, server, materialInstances, settings);

    app.addSystem(Stage::Render, updateSkinning, "RenderPlugin::updateSkinning");
    app.addSystem(Stage::Render, updateSkyboxes, "RenderPlugin::updateSkyboxes");
    app.addSystem(Stage::Render, render, "RenderPlugin::render");
}

}
