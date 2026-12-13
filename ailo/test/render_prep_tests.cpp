#include "Testing.h"

#include "common/BoundingSphere.h"
#include "ecs/Lights.h"
#include "ecs/Scene.h"
#include "ecs/SceneLighting.h"
#include "ecs/Transform.h"
#include "render/RenderScene.h"
#include "render/RenderPrep.h"
#include "render/Renderer.h"
#include "render/Renderable.h"
#include "render/Skybox.h"

#include <algorithm>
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
    CHECK_EQ(computeVisibility(box({ 0, 0, -10 }), true, true, frusta.view, frusta.cascades), kVisibleInView | visibleInCascade(0));
}

void testVisibilityOutsideView() {
    const TestFrusta frusta;
    // Right of the view frustum (x = 10 at z = -10), inside cascade 1 only.
    CHECK_EQ(computeVisibility(box({ 20, 0, -10 }), true, true, frusta.view, frusta.cascades), visibleInCascade(1));
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), true, true, frusta.view, frusta.cascades), 0u);
}

void testVisibilityNoShadowCasting() {
    const TestFrusta frusta;
    CHECK_EQ(computeVisibility(box({ 0, 0, -10 }), false, true, frusta.view, frusta.cascades), kVisibleInView);
    CHECK_EQ(computeVisibility(box({ 20, 0, -10 }), false, true, frusta.view, frusta.cascades), 0u);
}

void testVisibilityNoCulling() {
    const TestFrusta frusta;
    const uint32_t all = kVisibleInView | visibleInCascade(0) | visibleInCascade(1);
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), true, false, frusta.view, frusta.cascades), all);
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), false, false, frusta.view, frusta.cascades), kVisibleInView);
}

void testVisibilityIgnoresUnusedCascades() {
    const TestFrusta frusta;
    const std::span<const Frustum> firstCascade(frusta.cascades.data(), 1);
    CHECK_EQ(computeVisibility(box({ 20, 0, -10 }), true, true, frusta.view, firstCascade), 0u);
    CHECK_EQ(computeVisibility(box({ 0, 0, 10 }), true, false, frusta.view, firstCascade), kVisibleInView | visibleInCascade(0));
}

void testSortKeyOrder() {
    using material::BlendingMode;
    const uint64_t opaque = makeSortKey(BlendingMode::Opaque, kDefaultPriority, 50.0f);
    const uint64_t masked = makeSortKey(BlendingMode::Masked, kDefaultPriority, 1.0f);
    const uint64_t blended = makeSortKey(BlendingMode::Transparent, kDefaultPriority, 100.0f);
    CHECK_LT(opaque, masked);
    CHECK_LT(masked, blended);

    CHECK(!isMaskedSortKey(opaque) && !isBlendedSortKey(opaque));
    CHECK(isMaskedSortKey(masked) && !isBlendedSortKey(masked));
    CHECK(isBlendedSortKey(blended));
    CHECK(isBlendedSortKey(makeSortKey(BlendingMode::Add, kDefaultPriority, 1.0f)));
    CHECK(isBlendedSortKey(makeSortKey(BlendingMode::Fade, kDefaultPriority, 1.0f)));
}

void testSortKeyDepth() {
    using material::BlendingMode;
    CHECK_LT(makeSortKey(BlendingMode::Opaque, kDefaultPriority, 1.0f), makeSortKey(BlendingMode::Opaque, kDefaultPriority, 2.0f));
    CHECK_LT(makeSortKey(BlendingMode::Masked, kDefaultPriority, 1.0f), makeSortKey(BlendingMode::Masked, kDefaultPriority, 2.0f));
    CHECK_LT(makeSortKey(BlendingMode::Transparent, kDefaultPriority, 2.0f), makeSortKey(BlendingMode::Transparent, kDefaultPriority, 1.0f));
}

void testSortKeyPriority() {
    using material::BlendingMode;
    const uint64_t nearLast = makeSortKey(BlendingMode::Opaque, kLowestPriority, 1.0f);
    CHECK_LT(makeSortKey(BlendingMode::Opaque, kDefaultPriority, 100.0f), nearLast);
    CHECK_LT(makeSortKey(BlendingMode::Masked, kDefaultPriority, 100.0f), nearLast);
    CHECK_LT(nearLast, makeSortKey(BlendingMode::Transparent, 0, 100.0f));
    CHECK_LT(makeSortKey(BlendingMode::Masked, 0, 100.0f), makeSortKey(BlendingMode::Opaque, 1, 1.0f));
    CHECK_LT(makeSortKey(BlendingMode::Transparent, 0, 1.0f), makeSortKey(BlendingMode::Transparent, 1, 100.0f));

    CHECK(!isMaskedSortKey(nearLast) && !isBlendedSortKey(nearLast));
    CHECK(isMaskedSortKey(makeSortKey(BlendingMode::Masked, kLowestPriority, 1.0f)));
    CHECK(!isBlendedSortKey(makeSortKey(BlendingMode::Masked, 255, 1.0f)));
    CHECK_EQ(makeSortKey(BlendingMode::Opaque, 255, 1.0f), nearLast);
}

void testSortKeyNegativeDepth() {
    using material::BlendingMode;
    CHECK_EQ(makeSortKey(BlendingMode::Opaque, kDefaultPriority, -5.0f), makeSortKey(BlendingMode::Opaque, kDefaultPriority, 0.0f));
    CHECK_EQ(makeSortKey(BlendingMode::Transparent, kDefaultPriority, -5.0f), makeSortKey(BlendingMode::Transparent, kDefaultPriority, 0.0f));
}

RenderLight pointLight(const glm::vec3& position, float radius) {
    return {
        .type = RenderLight::Type::Point,
        .position = position,
        .radius = radius,
        .sphere = boundingSphere(position, radius),
    };
}

std::vector<float> sortedZPositions(std::span<const RenderLight> lights) {
    std::vector<float> result;
    for (const RenderLight& light : lights) result.push_back(light.position.z);
    std::ranges::sort(result);
    return result;
}

void testSelectDropsCulledLights() {
    const Frustum frustum = TestFrusta{}.view;
    std::vector<RenderLight> lights {
        pointLight({ 0, 0, 10 }, 1.0f),  // culled
        pointLight({ 0, 0, -50 }, 1.0f), // surface 49 away
        pointLight({ 0, 0, 20 }, 1.0f),  // culled
        pointLight({ 0, 0, -10 }, 1.0f), // 9
    };
    std::vector<float> scratch { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f };
    REQUIRE_EQ(selectVisibleLights(lights, frustum, glm::vec3(0.0f), 16, scratch), 2u);
    CHECK_EQ(sortedZPositions(std::span(lights).first(2)), (std::vector<float> { -50.0f, -10.0f }));
    CHECK_EQ(lights.size(), 4u);
}

void testSelectKeepsNearest() {
    const Frustum frustum = TestFrusta{}.view;
    const std::vector<RenderLight> source {
        pointLight({ 0, 0, -8 }, 1.0f),   // surface 7 away
        pointLight({ 0, 0, -40 }, 1.0f),  // 39
        pointLight({ 0, 0, -20 }, 15.0f), // 5: nearest by surface, farthest by center but one
        pointLight({ 0, 0, 30 }, 1.0f),   // culled
    };
    std::vector<float> scratch;

    std::vector<RenderLight> lights = source;
    REQUIRE_EQ(selectVisibleLights(lights, frustum, glm::vec3(0.0f), 2, scratch), 2u);
    CHECK_EQ(sortedZPositions(std::span(lights).first(2)), (std::vector<float> { -20.0f, -8.0f }));
    CHECK_EQ(lights[2].position.z, -40.0f);

    lights = source;
    REQUIRE_EQ(selectVisibleLights(lights, frustum, glm::vec3(0.0f), 1, scratch), 1u);
    CHECK_EQ(lights[0].position.z, -20.0f);
}

void testSelectNoLights() {
    std::vector<float> scratch { 1.0f };
    CHECK_EQ(selectVisibleLights({}, TestFrusta{}.view, glm::vec3(0.0f), 4, scratch), 0u);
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
    const glm::vec3 position(1, 0, 0);
    const glm::vec3 direction(0, -1, 0);
    return {
        .type = RenderLight::Type::Spot,
        .position = position,
        .direction = direction,
        .radius = 4.0f,
        .innerAngle = inner,
        .outerAngle = outer,
        .sphere = boundingSphere(position, direction, 4.0f, outer),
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
    CHECK_EQ(froxel.sphere, light.sphere);
    CHECK(near(froxel.position, light.position));
    CHECK(near(froxel.direction, light.direction));
    CHECK_NEAR(froxel.invSin, 1.0f / std::sin(0.5f), 1e-5f);
    CHECK_NEAR(froxel.cosSquared, std::cos(0.5f) * std::cos(0.5f), 1e-6f);
}

struct ExtractFixture {
    Scene scene;

    RenderScene extract() {
        RenderScene out;
        out.extractLights(scene);
        out.extractObjects(scene);
        return out;
    }
};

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
    REQUIRE_EQ(out.lights.size(), 1u);
    CHECK_EQ(out.lights[0].sphere, glm::vec4(0.0f, 0.0f, 0.0f, PointLight {}.radius));
}

void testExtractMissingTransform() {
    ExtractFixture fixture;
    Scene& scene = fixture.scene;
    const auto bare = scene.addEntity();
    scene.addComponent<Renderable>(bare, Renderable { .castShadows = false, .receiveShadows = false, .culling = false, .priority = 6 });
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
            CHECK(!object.culling);
            CHECK_EQ(object.priority, 6);
        } else {
            CHECK(near(glm::vec3(object.model[3]), glm::vec3(3, 4, 5)));
            CHECK(object.culling);
            CHECK_EQ(object.priority, kDefaultPriority);
        }
        CHECK(!object.skinned());
    }
}

void testExtractLightingDefaults() {
    RenderScene out;
    out.extractLighting(nullptr);
    const SceneLighting defaults {};
    CHECK(near(out.sunDirection, defaults.lightDirection));
    CHECK(near(out.sunColor, defaults.color));
    CHECK_EQ(out.sunIntensity, defaults.sunIntensity);
    CHECK_EQ(out.iblIntensity, defaults.iblIntensity);
    CHECK(out.indirectLight == nullptr);
}

// The material and mesh come from RenderPlugin's updateSkyboxes, which needs a device; an empty skybox has no sky.
void testExtractEmptySkybox() {
    RenderScene out;
    out.extractSkybox(nullptr);
    CHECK(out.objects.empty());
    const Skybox skybox {};
    out.extractSkybox(&skybox);
    CHECK(out.objects.empty());
}

void testExtractLighting() {
    const SceneLighting lighting {
        .lightDirection = { 0, -1, 0 },
        .sunIntensity = 3.0f,
        .color = { 1, 0.5f, 0.25f },
        .iblIntensity = 0.5f,
    };
    RenderScene out;
    out.extractLighting(&lighting);
    CHECK(near(out.sunDirection, glm::vec3(0, -1, 0)));
    CHECK(near(out.sunColor, glm::vec3(1, 0.5f, 0.25f)));
    CHECK_EQ(out.sunIntensity, 3.0f);
    CHECK_EQ(out.iblIntensity, 0.5f);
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
    const glm::vec4 sphere = boundingSphere(glm::vec3(1, 2, 3), glm::vec3(-1, 0, 0), 6.0f, 0.3f);
    CHECK(near(glm::vec3(light.sphere), glm::vec3(sphere)));
    CHECK_NEAR(light.sphere.w, sphere.w, 1e-6f);
}

}

void runRenderPrepTests() {
    ailo::test::run("render_prep/testVisibilityInsideView", testVisibilityInsideView);
    ailo::test::run("render_prep/testVisibilityOutsideView", testVisibilityOutsideView);
    ailo::test::run("render_prep/testVisibilityNoShadowCasting", testVisibilityNoShadowCasting);
    ailo::test::run("render_prep/testVisibilityNoCulling", testVisibilityNoCulling);
    ailo::test::run("render_prep/testVisibilityIgnoresUnusedCascades", testVisibilityIgnoresUnusedCascades);
    ailo::test::run("render_prep/testSortKeyOrder", testSortKeyOrder);
    ailo::test::run("render_prep/testSortKeyDepth", testSortKeyDepth);
    ailo::test::run("render_prep/testSortKeyPriority", testSortKeyPriority);
    ailo::test::run("render_prep/testSortKeyNegativeDepth", testSortKeyNegativeDepth);
    ailo::test::run("render_prep/testSelectDropsCulledLights", testSelectDropsCulledLights);
    ailo::test::run("render_prep/testSelectKeepsNearest", testSelectKeepsNearest);
    ailo::test::run("render_prep/testSelectNoLights", testSelectNoLights);
    ailo::test::run("render_prep/testPointLightUniform", testPointLightUniform);
    ailo::test::run("render_prep/testSpotLightUniform", testSpotLightUniform);
    ailo::test::run("render_prep/testSpotLightAngleClamping", testSpotLightAngleClamping);
    ailo::test::run("render_prep/testSpotFroxelLight", testSpotFroxelLight);
    ailo::test::run("render_prep/testExtractSkipsDisabled", testExtractSkipsDisabled);
    ailo::test::run("render_prep/testExtractMissingTransform", testExtractMissingTransform);
    ailo::test::run("render_prep/testExtractLightingDefaults", testExtractLightingDefaults);
    ailo::test::run("render_prep/testExtractEmptySkybox", testExtractEmptySkybox);
    ailo::test::run("render_prep/testExtractLighting", testExtractLighting);
    ailo::test::run("render_prep/testExtractSpotDirection", testExtractSpotDirection);
}
