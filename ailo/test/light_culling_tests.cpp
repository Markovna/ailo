#include "Testing.h"

#include "common/Frustum.h"
#include "ecs/Lights.h"

#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace ailo;

namespace {

// Camera at the origin looking down -Z, 90 degree vertical fov, near 0.1, far 100.
Frustum makeFrustum() {
    const glm::mat4 projection = glm::perspective(glm::half_pi<float>(), 1.0f, 0.1f, 100.0f);
    return Frustum(projection);
}

void testSphereInsideFrustum() {
    const Frustum frustum = makeFrustum();
    CHECK(frustum.intersects(glm::vec4(0.0f, 0.0f, -10.0f, 1.0f)));
}

void testSphereBehindCamera() {
    const Frustum frustum = makeFrustum();
    CHECK(!frustum.intersects(glm::vec4(0.0f, 0.0f, 10.0f, 1.0f)));
    // Reaches past the near plane.
    CHECK(frustum.intersects(glm::vec4(0.0f, 0.0f, 0.5f, 1.0f)));
}

void testSphereBeyondFarPlane() {
    const Frustum frustum = makeFrustum();
    CHECK(!frustum.intersects(glm::vec4(0.0f, 0.0f, -105.0f, 2.0f)));
    CHECK(frustum.intersects(glm::vec4(0.0f, 0.0f, -101.0f, 2.0f)));
}

void testSphereOutsideSidePlane() {
    const Frustum frustum = makeFrustum();
    // The right plane at z = -10 is x = 10; its normal is (-1, 0, -1) / sqrt(2).
    CHECK(!frustum.intersects(glm::vec4(13.0f, 0.0f, -10.0f, 2.0f)));
    CHECK(frustum.intersects(glm::vec4(12.0f, 0.0f, -10.0f, 2.0f)));
}

bool sphereContains(const glm::vec4& sphere, const glm::vec3& point) {
    return glm::length(point - glm::vec3(sphere)) <= sphere.w * 1.0001f;
}

// Apex, cap tip and rim points of the lit cone.
void checkSpotBounds(float outerAngle) {
    const SpotLight light { .radius = 4.0f, .outerAngle = outerAngle };
    const glm::vec3 position(1.0f, 2.0f, 3.0f);
    const glm::vec3 direction(0.0f, 0.0f, -1.0f);
    const glm::vec4 sphere = boundingSphere(light, position, direction);

    CHECK(sphere.w <= light.radius * 1.0001f);
    CHECK(sphereContains(sphere, position));
    CHECK(sphereContains(sphere, position + direction * light.radius));
    for (int i = 0; i < 8; i++) {
        const float phi = glm::two_pi<float>() * float(i) / 8.0f;
        const glm::vec3 side(std::cos(phi), std::sin(phi), 0.0f);
        const glm::vec3 rim = position + light.radius * (direction * std::cos(outerAngle) + side * std::sin(outerAngle));
        CHECK(sphereContains(sphere, rim));
    }
}

void testSpotBoundsNarrow() {
    checkSpotBounds(glm::radians(20.0f));
    const glm::vec4 sphere = boundingSphere(SpotLight { .radius = 4.0f, .outerAngle = glm::radians(20.0f) },
                                            glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK(sphere.w < 4.0f * 0.6f);
}

void testSpotBoundsWide() {
    checkSpotBounds(glm::radians(45.0f));
    checkSpotBounds(glm::radians(70.0f));
}

void testSpotBoundsHemisphere() {
    const SpotLight light { .radius = 4.0f, .outerAngle = glm::half_pi<float>() };
    const glm::vec4 sphere = boundingSphere(light, glm::vec3(1.0f), glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK_NEAR(sphere.w, 4.0f, 1e-5f);
    CHECK_NEAR(glm::length(glm::vec3(sphere) - glm::vec3(1.0f)), 0.0f, 1e-5f);
}

void testPointBounds() {
    const glm::vec4 sphere = boundingSphere(PointLight { .radius = 2.5f }, glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK_NEAR(sphere.x, 1.0f, 1e-6f);
    CHECK_NEAR(sphere.y, 2.0f, 1e-6f);
    CHECK_NEAR(sphere.z, 3.0f, 1e-6f);
    CHECK_NEAR(sphere.w, 2.5f, 1e-6f);
}

}

void runLightCullingTests() {
    ailo::test::run("light_culling/testSphereInsideFrustum", testSphereInsideFrustum);
    ailo::test::run("light_culling/testSphereBehindCamera", testSphereBehindCamera);
    ailo::test::run("light_culling/testSphereBeyondFarPlane", testSphereBeyondFarPlane);
    ailo::test::run("light_culling/testSphereOutsideSidePlane", testSphereOutsideSidePlane);
    ailo::test::run("light_culling/testSpotBoundsNarrow", testSpotBoundsNarrow);
    ailo::test::run("light_culling/testSpotBoundsWide", testSpotBoundsWide);
    ailo::test::run("light_culling/testSpotBoundsHemisphere", testSpotBoundsHemisphere);
    ailo::test::run("light_culling/testPointBounds", testPointBounds);
}
