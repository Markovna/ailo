#include "ChannelSampling.h"
#include "RootMotionExtraction.h"
#include "Testing.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <string>
#include <vector>

using namespace ailo::model;
using modelc::RootMotionSettings;
using modelc::RootRotation;
using modelc::RootTranslation;
using modelc::extractRootMotion;

namespace {

constexpr float kEps = 1e-4f;

glm::quat angle(float degrees, glm::vec3 axis) {
    return glm::angleAxis(glm::radians(degrees), axis);
}

// The armature is turned Z-up to the model's Y-up and scaled by 2, like an FBX: the root's local y is the model's z
// and its local z the model's -y.
std::vector<SkeletonNode> makeSkeleton() {
    const glm::mat4 armature = glm::scale(glm::mat4_cast(angle(90.0f, { 1, 0, 0 })), glm::vec3(2.0f));
    return {
        { "Armature", -1, armature },
        { "root", 0, glm::mat4(1.0f) },
        { "pelvis", 1, glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 1)) },
    };
}

// Over 1 s the root walks 2 along its y (4 forward in the model), sinks 0.5 along its z (1 down in the model) and turns
// 90 degrees about its z (-90 about the model's up), with a key halfway.
Clip makeClip() {
    Clip clip;
    clip.name = "walk";
    clip.duration = 1.0f;
    Channel& root = clip.channels.emplace_back();
    root.node = "root";
    root.positions = { { 0.0f, { 0, 0, 0 } }, { 0.5f, { 0, 1, 0.25f } }, { 1.0f, { 0, 2, 0.5f } } };
    root.rotations = { { 0.0f, angle(0.0f, { 0, 0, 1 }) }, { 0.5f, angle(45.0f, { 0, 0, 1 }) },
                       { 1.0f, angle(90.0f, { 0, 0, 1 }) } };
    root.scales = { { 0.0f, { 1, 1, 1 } }, { 1.0f, { 3, 3, 3 } } };
    return clip;
}

RootMotionSettings makeSettings() {
    return { .bone = "root" };
}

glm::mat4 boneTransform(const std::vector<SkeletonNode>& skeleton, const Channel& channel, float time) {
    const glm::vec3 position = modelc::sample(channel.positions, time, glm::vec3(0.0f));
    const glm::quat rotation = modelc::sample(channel.rotations, time, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    const glm::vec3 scale = modelc::sample(channel.scales, time, glm::vec3(1.0f));
    const glm::mat4 local = glm::scale(glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation), scale);
    return skeleton[0].localTransform * local;
}

glm::mat4 rootTransform(const RootMotionKey& key) {
    return glm::translate(glm::mat4(1.0f), key.position) * glm::mat4_cast(key.rotation);
}

void checkMatrix(const glm::mat4& a, const glm::mat4& b) {
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) CHECK_NEAR(a[c][r], b[c][r], kEps);
    }
}

void checkVec3(glm::vec3 a, glm::vec3 b) {
    CHECK_NEAR(a.x, b.x, kEps);
    CHECK_NEAR(a.y, b.y, kEps);
    CHECK_NEAR(a.z, b.z, kEps);
}

void checkQuat(const glm::quat& a, const glm::quat& b) {
    CHECK_NEAR(std::abs(glm::dot(a, b)), 1.0f, kEps);
}

// Moved by its root motion, the rewritten bone is where the source put it at every key.
void checkPoseKept(const std::vector<SkeletonNode>& skeleton, const Clip& source, const Clip& clip) {
    for (const RootMotionKey& key : clip.rootMotion) {
        checkMatrix(rootTransform(key) * boneTransform(skeleton, clip.channels[0], key.time),
                    boneTransform(skeleton, source.channels[0], key.time));
    }
}

void testHorizontalYaw() {
    const auto skeleton = makeSkeleton();
    const Clip source = makeClip();
    Clip clip = source;
    extractRootMotion(skeleton, clip, makeSettings());

    REQUIRE_EQ(clip.rootMotion.size(), 3);
    CHECK_EQ(clip.rootMotion[0].time, 0.0f);
    checkVec3(clip.rootMotion[0].position, glm::vec3(0.0f));
    checkQuat(clip.rootMotion[0].rotation, angle(0.0f, { 0, 1, 0 }));
    CHECK_EQ(clip.rootMotion[1].time, 0.5f);
    checkVec3(clip.rootMotion[1].position, { 0, 0, 2 });
    checkQuat(clip.rootMotion[1].rotation, angle(-45.0f, { 0, 1, 0 }));
    checkVec3(clip.rootMotion[2].position, { 0, 0, 4 });
    checkQuat(clip.rootMotion[2].rotation, angle(-90.0f, { 0, 1, 0 }));
    CHECK_NEAR(clip.rootMotionSpeed, 4.0f, kEps);

    checkPoseKept(skeleton, source, clip);
    CHECK_EQ(clip.channels[0].scales.size(), 2);
    CHECK_EQ(clip.channels[0].scales[1].value, glm::vec3(3.0f));

    // The sinking stays in the bone, and nothing else of it moves.
    for (const auto& key : clip.channels[0].positions) {
        checkVec3(glm::vec3(boneTransform(skeleton, clip.channels[0], key.time)[3]), { 0, -key.time, 0 });
    }
}

void testFull() {
    const auto skeleton = makeSkeleton();
    const Clip source = makeClip();
    Clip clip = source;
    RootMotionSettings settings = makeSettings();
    settings.translation = RootTranslation::Full;
    settings.rotation = RootRotation::Full;
    extractRootMotion(skeleton, clip, settings);

    REQUIRE_EQ(clip.rootMotion.size(), 3);
    checkVec3(clip.rootMotion[2].position, { 0, -1, 4 });
    checkPoseKept(skeleton, source, clip);

    // All its motion is the root's, so the bone stays as it starts.
    const Channel& root = clip.channels[0];
    for (size_t i = 0; i < root.positions.size(); i++) {
        checkVec3(root.positions[i].value, glm::vec3(0.0f));
        checkQuat(root.rotations[i].value, angle(0.0f, { 0, 0, 1 }));
    }
}

// A tilt about the model's x isn't yaw: it stays in the pose, and the root motion only turns about up.
void testTiltStays() {
    const auto skeleton = makeSkeleton();
    Clip source = makeClip();
    source.channels[0].rotations = { { 0.0f, angle(0.0f, { 1, 0, 0 }) },
                                     { 1.0f, angle(90.0f, { 0, 0, 1 }) * angle(30.0f, { 1, 0, 0 }) } };
    Clip clip = source;
    extractRootMotion(skeleton, clip, makeSettings());

    REQUIRE(!clip.rootMotion.empty());
    for (const RootMotionKey& key : clip.rootMotion) {
        CHECK_NEAR(key.rotation.x, 0.0f, kEps);
        CHECK_NEAR(key.rotation.z, 0.0f, kEps);
        CHECK_NEAR(key.position.y, 0.0f, kEps);
    }
    checkPoseKept(skeleton, source, clip);
}

// Keys of position and rotation at different times all become keys, and a clip that starts late gets one at 0.
void testKeyTimes() {
    const auto skeleton = makeSkeleton();
    Clip source = makeClip();
    source.channels[0].positions = { { 0.25f, { 0, 0, 0 } }, { 1.0f, { 0, 3, 0 } } };
    source.channels[0].rotations = { { 0.5f, angle(0.0f, { 0, 0, 1 }) } };
    Clip clip = source;
    extractRootMotion(skeleton, clip, makeSettings());

    REQUIRE_EQ(clip.rootMotion.size(), 4);
    const float times[] = { 0.0f, 0.25f, 0.5f, 1.0f };
    for (size_t i = 0; i < 4; i++) CHECK_EQ(clip.rootMotion[i].time, times[i]);
    checkVec3(clip.rootMotion[3].position, { 0, 0, 6 });
    CHECK_NEAR(clip.rootMotionSpeed, 6.0f, kEps);
    checkPoseKept(skeleton, source, clip);
}

void testStill() {
    const auto skeleton = makeSkeleton();

    // Sinking is all an idle root does here, and that stays in the pose.
    Clip idle = makeClip();
    idle.channels[0].positions = { { 0.0f, { 0, 0, 0 } }, { 1.0f, { 0, 0, 0.5f } } };
    idle.channels[0].rotations = { { 0.0f, angle(0.0f, { 0, 0, 1 }) } };
    const Clip source = idle;
    extractRootMotion(skeleton, idle, makeSettings());
    CHECK(idle.rootMotion.empty());
    CHECK_EQ(idle.rootMotionSpeed, 0.0f);
    REQUIRE_EQ(idle.channels[0].positions.size(), 2);
    CHECK_EQ(idle.channels[0].positions[1].value, source.channels[0].positions[1].value);

    Clip other = makeClip();
    other.channels[0].node = "pelvis";
    extractRootMotion(skeleton, other, makeSettings());
    CHECK(other.rootMotion.empty());

    // With rotation only, a walk forward stays in the pose.
    Clip walk = makeClip();
    walk.channels[0].rotations = { { 0.0f, angle(0.0f, { 0, 0, 1 }) } };
    RootMotionSettings settings = makeSettings();
    settings.translation = RootTranslation::None;
    extractRootMotion(skeleton, walk, settings);
    CHECK(walk.rootMotion.empty());
}

void testErrors() {
    Clip clip = makeClip();
    RootMotionSettings settings = makeSettings();
    settings.bone = "missing";
    CHECK_THROWS(extractRootMotion(makeSkeleton(), clip, settings));
}

}

void runRootMotionExtractionTests() {
    ailo::test::run("root_motion_extraction/testHorizontalYaw", testHorizontalYaw);
    ailo::test::run("root_motion_extraction/testFull", testFull);
    ailo::test::run("root_motion_extraction/testTiltStays", testTiltStays);
    ailo::test::run("root_motion_extraction/testKeyTimes", testKeyTimes);
    ailo::test::run("root_motion_extraction/testStill", testStill);
    ailo::test::run("root_motion_extraction/testErrors", testErrors);
}
