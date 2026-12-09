#include "Testing.h"

#include "common/BoundingSphere.h"
#include "ecs/Camera.h"
#include "ecs/Lights.h"
#include "ecs/Scene.h"
#include "ecs/SceneLighting.h"
#include "ecs/Transform.h"
#include "render/RenderExtract.h"
#include "render/RenderPrep.h"
#include "render/Renderable.h"

#include <array>
#include <cmath>
#include <span>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

using namespace ailo;

namespace {

bool near(const glm::vec3& a, const glm::vec3& b, float epsilon = 1e-5f) {
    return glm::length(a - b) <= epsilon;
}

Aabb box(const glm::vec3& center, float halfSize = 0.5f) {
    return { center - glm::vec3(halfSize), center + glm::vec3(halfSize) };
}

// View: camera at the origin looking down -Z, 90 degree fov. Cascade 0 covers x in [-5, 5], cascade 1 x in [15, 25].
struct TestFrusta {
    Frustum view = Frustum(glm::perspective(glm::half_pi<float>(), 1.0f, 0.1f, 100.0f));
    std::array<Frustum, 2> cascades {
        Frustum(glm::ortho(-5.0f, 5.0f, -5.0f, 5.0f, 0.1f, 100.0f)),
        Frustum(glm::ortho(15.0f, 25.0f, -5.0f, 5.0f, 0.1f, 100.0f)),
    };
};

void testVisibilityInsideView() {
    const TestFrusta frusta;
    CHECK_EQ(computeVisibility(box({ 0, 0, -10 }), true, false, frusta.view, frusta.cascades), kVisibleInView | visibleInCascade(0));
}

void testVisibilityOutsideView() {
    const TestFrusta frusta;
    // Right of the view frustum (x = 10 at z = -10), inside cascade 1 only.
    CHECK_EQ(computeVisibility(box({ 20, 0, -10 }), true, false, frusta.view, frusta.cascades), visibleInCascade(1));
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), true, false, frusta.view, frusta.cascades), 0u);
}

void testVisibilityNoShadowCasting() {
    const TestFrusta frusta;
    CHECK_EQ(computeVisibility(box({ 0, 0, -10 }), false, false, frusta.view, frusta.cascades), kVisibleInView);
    CHECK_EQ(computeVisibility(box({ 20, 0, -10 }), false, false, frusta.view, frusta.cascades), 0u);
}

void testVisibilitySkinned() {
    const TestFrusta frusta;
    const uint32_t all = kVisibleInView | visibleInCascade(0) | visibleInCascade(1);
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), true, true, frusta.view, frusta.cascades), all);
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), false, true, frusta.view, frusta.cascades), all);
}

void testVisibilityIgnoresUnusedCascades() {
    const TestFrusta frusta;
    const std::span<const Frustum> firstCascade(frusta.cascades.data(), 1);
    CHECK_EQ(computeVisibility(box({ 20, 0, -10 }), true, false, frusta.view, firstCascade), 0u);
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), true, true, frusta.view, firstCascade), kVisibleInView | visibleInCascade(0));
}

void testSortKeyOrder() {
    using material::BlendingMode;
    const uint64_t opaque = makeSortKey(BlendingMode::Opaque, 50.0f);
    const uint64_t masked = makeSortKey(BlendingMode::Masked, 1.0f);
    const uint64_t blended = makeSortKey(BlendingMode::Transparent, 100.0f);
    CHECK_LT(opaque, masked);
    CHECK_LT(masked, blended);

    CHECK(!isMaskedSortKey(opaque) && !isBlendedSortKey(opaque));
    CHECK(isMaskedSortKey(masked) && !isBlendedSortKey(masked));
    CHECK(isBlendedSortKey(blended));
    CHECK(isBlendedSortKey(makeSortKey(BlendingMode::Add, 1.0f)));
    CHECK(isBlendedSortKey(makeSortKey(BlendingMode::Fade, 1.0f)));
}

void testSortKeyDepth() {
    using material::BlendingMode;
    CHECK_LT(makeSortKey(BlendingMode::Opaque, 1.0f), makeSortKey(BlendingMode::Opaque, 2.0f));
    CHECK_LT(makeSortKey(BlendingMode::Masked, 1.0f), makeSortKey(BlendingMode::Masked, 2.0f));
    CHECK_LT(makeSortKey(BlendingMode::Transparent, 2.0f), makeSortKey(BlendingMode::Transparent, 1.0f));
}

void testSortKeyNegativeDepth() {
    using material::BlendingMode;
    CHECK_EQ(makeSortKey(BlendingMode::Opaque, -5.0f), makeSortKey(BlendingMode::Opaque, 0.0f));
    CHECK_EQ(makeSortKey(BlendingMode::Transparent, -5.0f), makeSortKey(BlendingMode::Transparent, 0.0f));
}

RenderLight pointLight(const glm::vec3& position, float radius) {
    return { .type = RenderLight::Type::Point, .position = position, .radius = radius };
}

void testSelectDropsCulledLights() {
    const Frustum frustum = TestFrusta{}.view;
    const std::vector<RenderLight> lights {
        pointLight({ 0, 0, -10 }, 1.0f),
        pointLight({ 0, 0, 10 }, 1.0f),
        pointLight({ 0, 0, -50 }, 1.0f),
    };
    std::vector<uint32_t> visible { 7, 8, 9 };
    selectVisibleLights(lights, frustum, glm::vec3(0.0f), 16, visible);
    CHECK_EQ(visible, (std::vector<uint32_t> { 0, 2 }));
}

void testSelectKeepsNearest() {
    const Frustum frustum = TestFrusta{}.view;
    const std::vector<RenderLight> lights {
        pointLight({ 0, 0, -8 }, 1.0f),   // surface 7 away
        pointLight({ 0, 0, -40 }, 1.0f),  // 39
        pointLight({ 0, 0, -20 }, 15.0f), // 5: nearest by surface, farthest by center but one
        pointLight({ 0, 0, 30 }, 1.0f),   // culled
    };
    std::vector<uint32_t> visible;
    selectVisibleLights(lights, frustum, glm::vec3(0.0f), 2, visible);
    REQUIRE_EQ(visible.size(), 2u);
    const bool expected = (visible[0] == 2 && visible[1] == 0) || (visible[0] == 0 && visible[1] == 2);
    CHECK(expected);

    selectVisibleLights(lights, frustum, glm::vec3(0.0f), 1, visible);
    CHECK_EQ(visible, (std::vector<uint32_t> { 2 }));
}

void testSelectNoLights() {
    std::vector<uint32_t> visible { 1 };
    selectVisibleLights({}, TestFrusta{}.view, glm::vec3(0.0f), 4, visible);
    CHECK(visible.empty());
}

void testPointLightUniform() {
    RenderLight light = pointLight({ 1, 2, 3 }, 2.0f);
    light.color = { 0.5f, 0.25f, 1.0f };
    light.intensity = 7.0f;

    const LightUniform uniform = toLightUniform(light);
    CHECK_EQ(uniform.lightPositionFalloff, glm::vec4(1, 2, 3, 0.25f));
    CHECK_EQ(uniform.lightColorIntensity, glm::vec4(0.5f, 0.25f, 1.0f, 7.0f));
    CHECK_EQ(uniform.type, 0u);

    const FroxelLight froxel = toFroxelLight(light);
    CHECK_EQ(froxel.sphere, glm::vec4(1, 2, 3, 2.0f));
    CHECK(std::isinf(froxel.invSin));
}

RenderLight spotLight(float inner, float outer) {
    return {
        .type = RenderLight::Type::Spot,
        .position = { 1, 0, 0 },
        .direction = { 0, -1, 0 },
        .radius = 4.0f,
        .innerAngle = inner,
        .outerAngle = outer,
    };
}

void testSpotLightUniform() {
    const RenderLight light = spotLight(0.2f, 0.5f);
    const LightUniform uniform = toLightUniform(light);
    CHECK_EQ(uniform.type, 1u);
    CHECK_NEAR(uniform.lightPositionFalloff.w, 1.0f / 16.0f, 1e-6f);
    CHECK(near(uniform.direction, light.direction));

    const float scale = 1.0f / (std::cos(0.2f) - std::cos(0.5f));
    CHECK_NEAR(uniform.scaleOffset.x, scale, 1e-3f);
    CHECK_NEAR(uniform.scaleOffset.y, -std::cos(0.5f) * scale, 1e-3f);
}

void testSpotLightAngleClamping() {
    // Inner wider than outer is clamped to outer; the scale is then capped at 1024.
    const LightUniform wideInner = toLightUniform(spotLight(0.9f, 0.5f));
    CHECK_NEAR(wideInner.scaleOffset.x, 1024.0f, 1e-3f);
    CHECK_NEAR(wideInner.scaleOffset.y, -std::cos(0.5f) * 1024.0f, 1e-2f);

    // Negative angles use their magnitude.
    const LightUniform negative = toLightUniform(spotLight(-0.2f, -0.5f));
    const LightUniform positive = toLightUniform(spotLight(0.2f, 0.5f));
    CHECK_NEAR(negative.scaleOffset.x, positive.scaleOffset.x, 1e-6f);
    CHECK_NEAR(negative.scaleOffset.y, positive.scaleOffset.y, 1e-6f);

    // The froxel cone is clamped to [0.5 degrees, 90 degrees].
    const FroxelLight narrow = toFroxelLight(spotLight(0.0f, 0.0f));
    CHECK_NEAR(narrow.invSin, 1.0f / std::sin(glm::radians(0.5f)), 1e-2f);
    const FroxelLight wide = toFroxelLight(spotLight(0.0f, 3.0f));
    CHECK_NEAR(wide.invSin, 1.0f, 1e-6f);
    CHECK_NEAR(wide.cosSquared, 0.0f, 1e-6f);
}

void testSpotFroxelLight() {
    const RenderLight light = spotLight(0.2f, 0.5f);
    const FroxelLight froxel = toFroxelLight(light);
    CHECK_EQ(froxel.sphere, boundingSphere(light.position, light.direction, light.radius, light.outerAngle));
    CHECK(near(froxel.position, light.position));
    CHECK(near(froxel.direction, light.direction));
    CHECK_NEAR(froxel.invSin, 1.0f / std::sin(0.5f), 1e-5f);
    CHECK_NEAR(froxel.cosSquared, std::cos(0.5f) * std::cos(0.5f), 1e-6f);
}

struct ExtractFixture {
    Scene scene;
    entt::entity camera;

    ExtractFixture() {
        camera = scene.addEntity();
        scene.addComponent<Camera>(camera);
        scene.addComponent<TransformComponent>(camera, Transform { .position = { 0, 1, 5 } });
    }

    RenderScene extract() {
        Query<Renderable, Exclude<Disabled>> renderables(scene.registry());
        Query<Camera, TransformComponent> cameras(scene.registry());
        RenderScene out;
        extractRenderScene(scene, renderables, cameras, glm::ivec2(800, 600), out);
        return out;
    }
};

void testExtractView() {
    ExtractFixture fixture;
    const RenderScene out = fixture.extract();
    CHECK_EQ(out.view.extent, glm::ivec2(800, 600));
    CHECK(near(glm::vec3(glm::inverse(out.view.view)[3]), glm::vec3(0, 1, 5)));
}

void testExtractSkipsDisabled() {
    ExtractFixture fixture;
    Scene& scene = fixture.scene;
    const auto enabled = scene.addEntity();
    scene.addComponent<Renderable>(enabled);
    const auto disabled = scene.addEntity();
    scene.addComponent<Renderable>(disabled);
    scene.addComponent<Disabled>(disabled);

    const auto light = scene.addEntity();
    scene.addComponent<PointLight>(light);
    scene.addComponent<TransformComponent>(light, Transform {});
    const auto disabledLight = scene.addEntity();
    scene.addComponent<PointLight>(disabledLight);
    scene.addComponent<TransformComponent>(disabledLight, Transform {});
    scene.addComponent<Disabled>(disabledLight);

    const RenderScene out = fixture.extract();
    REQUIRE_EQ(out.objects.size(), 1u);
    CHECK_EQ(out.objects[0].debugId, entt::to_integral(enabled));
    CHECK_EQ(out.lights.size(), 1u);
}

void testExtractMissingTransform() {
    ExtractFixture fixture;
    Scene& scene = fixture.scene;
    const auto bare = scene.addEntity();
    scene.addComponent<Renderable>(bare, Renderable { .castShadows = false, .receiveShadows = false });
    const auto moved = scene.addEntity();
    scene.addComponent<Renderable>(moved);
    scene.addComponent<TransformComponent>(moved, Transform { .position = { 3, 4, 5 } });

    const RenderScene out = fixture.extract();
    REQUIRE_EQ(out.objects.size(), 2u);
    for (const RenderObject& object : out.objects) {
        if (object.debugId == entt::to_integral(bare)) {
            CHECK_EQ(object.model, glm::mat4(1.0f));
            CHECK(!object.castShadows);
            CHECK(!object.receiveShadows);
        } else {
            CHECK(near(glm::vec3(object.model[3]), glm::vec3(3, 4, 5)));
        }
        CHECK(!object.skinned());
    }
}

void testExtractLightingDefaults() {
    ExtractFixture fixture;
    const RenderScene out = fixture.extract();
    const SceneLighting defaults {};
    CHECK(near(out.sun.direction, defaults.lightDirection));
    CHECK(near(out.sun.color, defaults.color));
    CHECK_EQ(out.sun.intensity, defaults.sunIntensity);
    CHECK_EQ(out.environment.iblIntensity, defaults.iblIntensity);
    CHECK(out.environment.indirectLight == nullptr);
    CHECK(out.environment.skybox == nullptr);
}

void testExtractLighting() {
    ExtractFixture fixture;
    fixture.scene.addComponent<SceneLighting>(fixture.camera, SceneLighting {
        .lightDirection = { 0, -1, 0 },
        .sunIntensity = 3.0f,
        .color = { 1, 0.5f, 0.25f },
        .iblIntensity = 0.5f,
    });
    const RenderScene out = fixture.extract();
    CHECK(near(out.sun.direction, glm::vec3(0, -1, 0)));
    CHECK(near(out.sun.color, glm::vec3(1, 0.5f, 0.25f)));
    CHECK_EQ(out.sun.intensity, 3.0f);
    CHECK_EQ(out.environment.iblIntensity, 0.5f);
}

void testExtractSpotDirection() {
    ExtractFixture fixture;
    Scene& scene = fixture.scene;
    const auto spot = scene.addEntity();
    scene.addComponent<SpotLight>(spot, SpotLight { .radius = 6.0f, .innerAngle = 0.1f, .outerAngle = 0.3f });
    // Yaw 90 degrees left: forward (-Z) turns to -X.
    scene.addComponent<TransformComponent>(spot, Transform {
        .position = { 1, 2, 3 },
        .rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0, 1, 0)),
    });

    const RenderScene out = fixture.extract();
    REQUIRE_EQ(out.lights.size(), 1u);
    const RenderLight& light = out.lights[0];
    CHECK(light.type == RenderLight::Type::Spot);
    CHECK(near(light.position, glm::vec3(1, 2, 3)));
    CHECK(near(light.direction, glm::vec3(-1, 0, 0)));
    CHECK_EQ(light.radius, 6.0f);
    CHECK_EQ(light.innerAngle, 0.1f);
    CHECK_EQ(light.outerAngle, 0.3f);
}

}

void runRenderPrepTests() {
    ailo::test::run("render_prep/testVisibilityInsideView", testVisibilityInsideView);
    ailo::test::run("render_prep/testVisibilityOutsideView", testVisibilityOutsideView);
    ailo::test::run("render_prep/testVisibilityNoShadowCasting", testVisibilityNoShadowCasting);
    ailo::test::run("render_prep/testVisibilitySkinned", testVisibilitySkinned);
    ailo::test::run("render_prep/testVisibilityIgnoresUnusedCascades", testVisibilityIgnoresUnusedCascades);
    ailo::test::run("render_prep/testSortKeyOrder", testSortKeyOrder);
    ailo::test::run("render_prep/testSortKeyDepth", testSortKeyDepth);
    ailo::test::run("render_prep/testSortKeyNegativeDepth", testSortKeyNegativeDepth);
    ailo::test::run("render_prep/testSelectDropsCulledLights", testSelectDropsCulledLights);
    ailo::test::run("render_prep/testSelectKeepsNearest", testSelectKeepsNearest);
    ailo::test::run("render_prep/testSelectNoLights", testSelectNoLights);
    ailo::test::run("render_prep/testPointLightUniform", testPointLightUniform);
    ailo::test::run("render_prep/testSpotLightUniform", testSpotLightUniform);
    ailo::test::run("render_prep/testSpotLightAngleClamping", testSpotLightAngleClamping);
    ailo::test::run("render_prep/testSpotFroxelLight", testSpotFroxelLight);
    ailo::test::run("render_prep/testExtractView", testExtractView);
    ailo::test::run("render_prep/testExtractSkipsDisabled", testExtractSkipsDisabled);
    ailo::test::run("render_prep/testExtractMissingTransform", testExtractMissingTransform);
    ailo::test::run("render_prep/testExtractLightingDefaults", testExtractLightingDefaults);
    ailo::test::run("render_prep/testExtractLighting", testExtractLighting);
    ailo::test::run("render_prep/testExtractSpotDirection", testExtractSpotDirection);
}
