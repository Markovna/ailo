#include "SandboxPlugin.h"

#include <cmath>
#include <unordered_map>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include "app/App.h"
#include "app/SystemGame.h"
#include "assets/AssetServer.h"
#include "ecs/AnimatorComponent.h"
#include "ecs/Camera.h"
#include "ecs/Lights.h"
#include "ecs/SceneLighting.h"
#include "ecs/Spawn.h"
#include "physics/PhysicsWorld.h"
#include "render/MaterialInstance.h"
#include "render/Model.h"
#include "render/RenderAPI.h"
#include "render/Renderable.h"
#include "render/Renderer.h"
#include "render/Skybox.h"
#include "render/Texture.h"
#include "ui/OrbitCameraPlugin.h"

namespace ailo {

namespace {

// Plays every clip in turn, crossfading into the next one before the current one ends.
void cycleClips(Scene& scene, Entity entity, AssetStorage<AnimGraph>& graphs) {
    constexpr float kCrossFade = 0.3f;

    auto* animator = scene.registry().try_get<AnimatorComponent>(entity);
    if (!animator || animator->clips.empty()) {
        return;
    }

    const auto& clips = animator->clips;
    const auto count = static_cast<uint16_t>(clips.size());
    AnimGraph::MachineBuilder machine;
    for (const auto& clip : clips) {
        machine.state(clip->name, count == 1);
    }
    if (count > 1) {
        for (uint16_t i = 0; i < count; ++i) {
            machine.transition(i, static_cast<uint16_t>((i + 1) % count), {
                .fadeDuration = kCrossFade,
                .exitTime = clips[i]->duration - kCrossFade,
            });
        }
    }
    animator->setGraph(graphs.emplace(noname_t {}, AnimGraph::Builder {}.root(std::move(machine)).build()));
}

void addPointLight(Scene& scene, const glm::vec3& position, const PointLight& light) {
    const Entity entity = scene.addEntity();
    scene.addComponent<TransformComponent>(entity, Transform { .position = position });
    scene.addComponent<PointLight>(entity, light);
}

void addSpotLight(Scene& scene, const glm::vec3& position, const glm::vec3& direction, const SpotLight& light) {
    const Entity entity = scene.addEntity();
    // Spots are round, so roll doesn't matter. +X up keeps quatLookAt well defined for the vertical ones.
    scene.addComponent<TransformComponent>(entity, Transform {
        .position = position,
        .rotation = glm::quatLookAt(glm::normalize(direction), glm::vec3(1.0f, 0.0f, 0.0f)),
    });
    scene.addComponent<SpotLight>(entity, light);
}

// Positions are in Sponza's scaled space (the model is authored with a 0.008 root scale).
void addSponzaLights(Scene& scene) {
    constexpr glm::vec3 kFire { 1.0f, 0.55f, 0.2f };
    constexpr glm::vec3 kLamp { 1.0f, 0.75f, 0.45f };
    constexpr glm::vec3 kMoon { 0.45f, 0.6f, 1.0f };
    constexpr float kArcadeBays[] { -6.4f, -3.5f, -0.5f, 2.4f, 5.4f };

    // Fires in the four hanging bowls around the atrium.
    for (const float x : { -4.95f, 3.9f }) {
        for (const float z : { -1.76f, 1.15f }) {
            addPointLight(scene, { x, 1.15f, z }, { .color = kFire, .intensity = 3.0f, .radius = 4.5f });
        }
    }

    // Lamps under each ground-floor arcade bay on both sides.
    for (const float x : kArcadeBays) {
        for (const float z : { -3.8f, 3.3f }) {
            addPointLight(scene, { x, 2.6f, z }, { .color = kLamp, .intensity = 1.5f, .radius = 3.5f });
        }
    }

    // Dimmer, cooler light along the upper gallery.
    for (const float x : kArcadeBays) {
        for (const float z : { -3.8f, 3.3f }) {
            addPointLight(scene, { x, 5.4f, z }, { .color = kMoon, .intensity = 0.8f, .radius = 3.5f });
        }
    }

    // Uplights above the planters and hanging bowls, aimed at the banners hanging from the gallery railing.
    for (const float x : { -4.95f, -1.95f, 0.95f, 3.9f }) {
        for (const auto& [z, toBanner] : { std::pair { 1.2f, 0.44f }, std::pair { -1.8f, -0.42f } }) {
            addSpotLight(scene, { x, 1.9f, z }, glm::vec3(0.0f, 1.5f, toBanner), {
                .color = kLamp,
                .intensity = 2.5f,
                .radius = 3.0f,
                .innerAngle = glm::radians(20.0f),
                .outerAngle = glm::radians(35.0f),
            });
        }
    }

    // Candles along the top-floor colonnade.
    for (const float x : kArcadeBays) {
        for (const float z : { -2.7f, 2.0f }) {
            addPointLight(scene, { x, 8.5f, z }, { .color = kFire, .intensity = 0.8f, .radius = 3.0f });
        }
    }

    // The covered halls past each end of the atrium, continuing the arcade lamps and gallery light.
    for (const float x : { -9.8f, 8.8f }) {
        for (const float z : { -3.8f, 3.3f }) {
            addPointLight(scene, { x, 2.6f, z }, { .color = kLamp, .intensity = 1.5f, .radius = 3.5f });
        }
        for (const float z : { -3.8f, -0.3f, 3.3f }) {
            addPointLight(scene, { x, 5.4f, z }, { .color = kMoon, .intensity = 0.8f, .radius = 3.5f });
        }
    }

    // Low lanterns at the outer planters.
    for (const float x : { -7.7f, 6.67f }) {
        for (const float z : { -1.8f, 1.2f }) {
            addPointLight(scene, { x, 0.9f, z }, { .color = kFire, .intensity = 1.0f, .radius = 2.5f });
        }
    }

    // Lion-head fountains on the end walls.
    addPointLight(scene, { 9.4f, 1.6f, -0.3f }, { .color = kFire, .intensity = 2.0f, .radius = 3.0f });
    addPointLight(scene, { -10.4f, 1.6f, -0.3f }, { .color = kFire, .intensity = 2.0f, .radius = 3.0f });
}

void setupScene(Scene& scene, AssetServer& server, AssetStorage<Mesh>& meshes,
                AssetStorage<MaterialInstance>& materialInstances, AssetStorage<AnimGraph>& graphs,
                RenderAPI& api) {
    scene::spawn(scene,
        TransformComponent { },
        Camera { .exposure = 1.2 },
        OrbitCamera { .distance = 10.0f },
        Skybox(server, api, materialInstances, server.load<Texture>("textures/rogland_clear_night_skybox.tex")),
        SceneLighting {
            .indirectLight = server.load<IndirectLight>("textures/rogland_clear_night_4k.light"),
            .lightDirection = glm::normalize(glm::vec3(0.2, -1.1, 0.28)),
            .sunIntensity = 3.0f,
            .iblIntensity = 0.5f,
        });

    addSponzaLights(scene);

    const glm::quat yaw90 = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    scene::spawnPrefab(scene, server.load<Model>("models/sponza/Sponza.gltf.model"));
    const Entity kick = scene::spawnPrefab(scene, server.load<Model>("models/Roundhouse Kick.fbx.model"), {
        .rotation = yaw90,
        .scale = glm::vec3(0.01f),
    });
    cycleClips(scene, kick, graphs);
    scene::spawnPrefab(scene, server.load<Model>("models/DamagedHelmet.glb.model"), {
        .position = { 1.2f, 3.0f, 0.0f },
        .rotation = yaw90,
        .scale = glm::vec3(0.6f),
    });

    // Physics playground next to the character: a static slab (top face at y = 0) and a few falling cubes.
    scene::spawnCube(scene, api, materialInstances, server,
        { .position = { 3.0f, -0.13f, 0.0f }, .scale = { 4.0f, 0.2f, 4.0f } },
        MotionType::Static
    );
    for (int i = 0; i < 6; i++) {
        scene::spawnCube(scene, api, materialInstances, server, {
            .position = { 3.0f + 0.15f * (i % 2), 1.0f + 0.8f * i, 0.1f * (i % 3) },
            .rotation = glm::angleAxis(0.3f * i, glm::normalize(glm::vec3(1.0f, 1.0f, 0.0f))),
            .scale = glm::vec3(0.25f),
        }, MotionType::Dynamic);
    }

    // Stage lighting for the props: key and rim on the character (which faces +X), one spot on the helmet, one over the slab.
    const auto addSpotAt = [&](const glm::vec3& position, const glm::vec3& target, const SpotLight& light) {
        addSpotLight(scene, position, target - position, light);
    };
    addSpotAt({ 2.5f, 3.0f, 1.2f }, { 0.0f, 1.0f, 0.0f }, {
        .color = { 1.0f, 0.9f, 0.8f }, .intensity = 12.0f, .radius = 6.0f,
        .innerAngle = glm::radians(15.0f), .outerAngle = glm::radians(25.0f),
    });
    addSpotAt({ -2.0f, 3.0f, -1.0f }, { 0.0f, 1.3f, 0.0f }, {
        .color = { 0.5f, 0.7f, 1.0f }, .intensity = 10.0f, .radius = 5.0f,
        .innerAngle = glm::radians(15.0f), .outerAngle = glm::radians(25.0f),
    });
    addSpotAt({ 2.8f, 3.8f, 0.8f }, { 1.2f, 3.0f, 0.0f }, {
        .intensity = 4.0f, .radius = 4.0f,
        .innerAngle = glm::radians(15.0f), .outerAngle = glm::radians(25.0f),
    });
    addSpotAt({ 3.0f, 4.5f, 0.0f }, { 3.0f, 0.0f, 0.0f }, {
        .intensity = 20.0f, .radius = 6.0f,
        .innerAngle = glm::radians(25.0f), .outerAngle = glm::radians(40.0f),
    });

    // useMaterial(scene, api, materialInstances, server, server.load<Material>(kToonMaterial));
}

void drawConsole(Scene& scene, AssetServer& server, AssetStorage<MaterialInstance>& materialInstances,
                 RenderAPI& api, Renderer& renderer, const PhysicsWorld* physics) {
    ImGui::Begin("Console");
    ImGui::Text("FPS: %f", ImGui::GetIO().Framerate);
    if (physics) {
        const PhysicsStats& stats = physics->stats();
        ImGui::Text("Physics: %u bodies (%u active), step %.3f ms", stats.numBodies, stats.numActiveBodies, stats.stepMs);
        if (ImGui::Button("Drop cube")) {
            static int dropped = 0;
            dropped++;
            scene::spawnCube(scene, api, materialInstances, server, {
                .position = { 3.0f + 0.3f * std::sin(dropped * 1.7f), 4.0f, 0.3f * std::cos(dropped * 1.3f) },
                .rotation = glm::angleAxis(0.7f * dropped, glm::normalize(glm::vec3(1.0f, 0.5f, 0.2f))),
                .scale = glm::vec3(0.25f),
            }, MotionType::Dynamic);
        }
    }
    if (ImGui::CollapsingHeader("Shadows")) {
        ShadowSettings& shadows = renderer.shadowSettings();
        int cascadeCount = shadows.cascadeCount;
        if (ImGui::SliderInt("Cascades", &cascadeCount, 1, kMaxShadowCascades)) {
            shadows.cascadeCount = static_cast<uint8_t>(cascadeCount);
        }
        ImGui::SliderFloat("Distance", &shadows.distance, 5.0f, 200.0f);
        ImGui::SliderFloat("Split lambda", &shadows.splitLambda, 0.0f, 1.0f);
        ImGui::SliderFloat("Blend", &shadows.blendFraction, 0.0f, 0.5f);
        ImGui::SliderFloat("Caster distance", &shadows.casterDistance, 0.0f, 100.0f);
        ImGui::Checkbox("Visualize cascades", &shadows.visualizeCascades);
    }
    ImGui::End();
}

}

void SandboxPlugin::build(App& app) {
    app.insertResourceAs<Game, SystemGame>(SystemGame::Systems {
        .start = { app.bind(setupScene, "Sandbox::setupScene") },
        .update = { app.bind(drawConsole, "Sandbox::drawConsole") },
    });
}

}
