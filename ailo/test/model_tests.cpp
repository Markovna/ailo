#include "render/material/MaterialPackage.h"
#include "render/model/ModelPackage.h"
#include "Testing.h"

#include "embedded/materials.h"

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace ailo;
using namespace ailo::model;

namespace {

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

template<typename V>
Mesh makeMesh(VertexLayout layout, const std::vector<V>& vertices, std::vector<uint32_t> indices) {
    Mesh mesh;
    mesh.layout = layout;
    mesh.vertexCount = uint32_t(vertices.size());
    mesh.vertices.resize(vertices.size() * sizeof(V));
    std::memcpy(mesh.vertices.data(), vertices.data(), mesh.vertices.size());
    mesh.indices = std::move(indices);
    return mesh;
}

texture::TexturePackage makeTexture() {
    texture::TexturePackage tex;
    tex.format = TextureFormat::RGBA8;
    tex.width = 2;
    tex.height = 1;
    tex.generateMipmaps = true;
    tex.data = { 1, 2, 3, 4, 5, 6, 7, 8 };
    return tex;
}

ModelPackage makePackage() {
    ModelPackage pkg;

    std::vector<StaticVertex> quad(4);
    for (int i = 0; i < 4; i++) quad[i].position = glm::vec3(float(i), 0.0f, 0.0f);
    pkg.meshes.push_back(makeMesh(VertexLayout::Static, quad, { 0, 1, 2, 2, 3, 0 }));

    std::vector<SkinnedVertex> triangle(3);
    triangle[1].boneIndices = glm::ivec4(1, 0, 0, 0);
    triangle[1].boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    pkg.meshes.push_back(makeMesh(VertexLayout::Skinned, triangle, { 0, 1, 2 }));
    pkg.meshes.back().skin = 0;

    Material& lit = pkg.materials.emplace_back();
    lit.name = "Stone";
    lit.material = "assets/materials/lit.mat";
    lit.floats.push_back({ "baseColorFactor", 4, { 0.5f, 0.25f, 1.0f, 1.0f } });
    lit.floats.push_back({ "roughnessFactor", 1, { 0.75f } });
    lit.textures.push_back({ "baseColorMap", { TextureSource::Uri, "textures/stone.png", 0 } });
    lit.textures.push_back({ "normalMap", { TextureSource::Embedded, "", 0 } });
    lit.textures.push_back({ "metallicRoughnessMap", { TextureSource::Key, "builtin://textures/white", 0 } });
    lit.alphaCutoff = 0.25f;

    Material& skin = pkg.materials.emplace_back();
    skin.name = "Skin";
    skin.material = "assets/materials/toon";

    pkg.instances.push_back({ 0, 0, glm::mat4(1.0f) });
    pkg.instances.push_back({ 1, 1, glm::mat4(2.0f) });

    pkg.skeleton.push_back({ "Armature", -1, glm::mat4(1.0f) });
    pkg.skeleton.push_back({ "Hips", 0, glm::mat4(3.0f) });
    pkg.skeleton.push_back({ "Spine", 1, glm::mat4(1.0f) });

    pkg.skins.push_back({ { 2, 1 }, { glm::mat4(1.0f), glm::mat4(0.5f) } });

    Clip& clip = pkg.clips.emplace_back();
    clip.name = "Kick";
    clip.ticksPerSecond = 30.0f;
    clip.duration = 2.0f;
    Channel& channel = clip.channels.emplace_back();
    channel.node = "Hips";
    channel.positions = { { 0.0f, { 1, 2, 3 } }, { 1.0f, { 4, 5, 6 } } };
    channel.rotations = { { 0.5f, glm::quat(0.5f, 0.1f, 0.2f, 0.3f) } };
    channel.scales = { { 0.0f, { 1, 1, 1 } } };
    clip.syncMarkers = { { "LeftFoot", 0.25f }, { "RightFoot", 1.25f } };
    clip.rootMotion = { { 0.0f }, { 2.0f, { 0, 0, 3 }, glm::quat(0.0f, 0.0f, 1.0f, 0.0f) } };
    clip.rootMotionSpeed = 1.5f;

    pkg.textures.push_back(makeTexture());
    return pkg;
}

std::optional<ModelPackage> roundTrip(const ModelPackage& pkg, std::string& error) {
    auto bytes = pkg.serialize();
    return ModelPackage::deserialize(bytes, error);
}

void testRoundTrip() {
    ModelPackage pkg = makePackage();
    CHECK(pkg.validate().empty());

    std::string error;
    auto out = roundTrip(pkg, error);
    REQUIRE(out && error.empty());

    REQUIRE_EQ(out->meshes.size(), 2);
    CHECK_EQ(out->meshes[0].layout, VertexLayout::Static);
    CHECK_EQ(out->meshes[0].vertexCount, 4);
    CHECK_EQ(out->meshes[0].vertices, pkg.meshes[0].vertices);
    CHECK_EQ(out->meshes[0].indices, pkg.meshes[0].indices);
    CHECK_EQ(out->meshes[1].layout, VertexLayout::Skinned);
    CHECK_EQ(out->meshes[1].vertices, pkg.meshes[1].vertices);
    CHECK_EQ(out->meshes[0].skin, -1);
    CHECK_EQ(out->meshes[1].skin, 0);

    REQUIRE_EQ(out->materials.size(), 2);
    const auto& lit = out->materials[0];
    CHECK(lit.name == "Stone" && lit.material == "assets/materials/lit.mat");
    REQUIRE_EQ(lit.floats.size(), 2);
    CHECK(lit.floats[0].name == "baseColorFactor" && lit.floats[0].components == 4);
    CHECK_EQ(lit.floats[0].value[1], 0.25f);
    CHECK(lit.floats[1].components == 1 && lit.floats[1].value[0] == 0.75f);
    REQUIRE(lit.alphaCutoff.has_value());
    CHECK_EQ(*lit.alphaCutoff, 0.25f);
    CHECK(!out->materials[1].alphaCutoff);
    REQUIRE_EQ(lit.textures.size(), 3);
    CHECK(lit.textures[0].texture.source == TextureSource::Uri && lit.textures[0].texture.path == "textures/stone.png");
    CHECK(lit.textures[1].texture.source == TextureSource::Embedded && lit.textures[1].texture.embeddedIndex == 0);
    CHECK_EQ(lit.textures[2].texture.source, TextureSource::Key);
    CHECK(out->materials[1].floats.empty() && out->materials[1].textures.empty());

    REQUIRE_EQ(out->instances.size(), 2);
    CHECK(out->instances[1].mesh == 1 && out->instances[1].material == 1);
    CHECK_EQ(out->instances[1].transform, glm::mat4(2.0f));

    REQUIRE_EQ(out->skeleton.size(), 3);
    CHECK(out->skeleton[1].name == "Hips" && out->skeleton[1].parent == 0);
    CHECK_EQ(out->skeleton[1].localTransform, glm::mat4(3.0f));

    REQUIRE_EQ(out->skins.size(), 1);
    CHECK_EQ(out->skins[0].nodeIndices, std::vector<uint32_t>({ 2, 1 }));
    REQUIRE_EQ(out->skins[0].inverseBinds.size(), 2);
    CHECK_EQ(out->skins[0].inverseBinds[1], glm::mat4(0.5f));

    REQUIRE_EQ(out->clips.size(), 1);
    const auto& clip = out->clips[0];
    CHECK(clip.name == "Kick" && clip.ticksPerSecond == 30.0f && clip.duration == 2.0f);
    REQUIRE_EQ(clip.channels.size(), 1);
    CHECK_EQ(clip.channels[0].node, "Hips");
    REQUIRE_EQ(clip.channels[0].positions.size(), 2);
    CHECK_EQ(clip.channels[0].positions[1].value, glm::vec3(4, 5, 6));
    REQUIRE_EQ(clip.channels[0].rotations.size(), 1);
    CHECK_EQ(clip.channels[0].rotations[0].time, 0.5f);
    CHECK_EQ(clip.channels[0].rotations[0].value, glm::quat(0.5f, 0.1f, 0.2f, 0.3f));
    CHECK_EQ(clip.channels[0].scales.size(), 1);
    REQUIRE_EQ(clip.syncMarkers.size(), 2);
    CHECK(clip.syncMarkers[0].name == "LeftFoot" && clip.syncMarkers[0].time == 0.25f);
    CHECK(clip.syncMarkers[1].name == "RightFoot" && clip.syncMarkers[1].time == 1.25f);
    REQUIRE_EQ(clip.rootMotion.size(), 2);
    CHECK_EQ(clip.rootMotion[0].rotation, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    CHECK(clip.rootMotion[1].time == 2.0f && clip.rootMotion[1].position == glm::vec3(0, 0, 3));
    CHECK_EQ(clip.rootMotion[1].rotation, glm::quat(0.0f, 0.0f, 1.0f, 0.0f));
    CHECK_EQ(clip.rootMotionSpeed, 1.5f);

    REQUIRE_EQ(out->textures.size(), 1);
    CHECK(out->textures[0].data == pkg.textures[0].data && out->textures[0].generateMipmaps);
}

void testIndexWidth() {
    ModelPackage pkg;
    pkg.meshes.push_back(makeMesh(VertexLayout::Static, std::vector<StaticVertex>(65536), { 0, 1, 65535 }));
    pkg.meshes.push_back(makeMesh(VertexLayout::Static, std::vector<StaticVertex>(65537), { 0, 1, 65536 }));
    CHECK(fitsUint16Indices(pkg.meshes[0]) && !fitsUint16Indices(pkg.meshes[1]));
    CHECK(pkg.validate().empty());

    std::string error;
    auto out = roundTrip(pkg, error);
    REQUIRE(out && error.empty());
    CHECK_EQ(out->meshes[0].indices, pkg.meshes[0].indices);
    CHECK_EQ(out->meshes[1].indices, pkg.meshes[1].indices);

    // One more vertex switches the mesh to 32-bit indices, 2 more bytes per index.
    ModelPackage wide = pkg;
    wide.meshes.pop_back();
    ModelPackage narrow = wide;
    wide.meshes[0].vertices.resize(size_t(65537) * sizeof(StaticVertex));
    wide.meshes[0].vertexCount = 65537;
    CHECK_EQ(wide.serialize().size() - narrow.serialize().size(), sizeof(StaticVertex) + 3 * sizeof(uint16_t));
}

void testEmptyPackage() {
    std::string error;
    auto out = roundTrip(ModelPackage {}, error);
    CHECK(out && out->meshes.empty() && out->instances.empty() && out->skeleton.empty());
}

void testValidate() {
    {
        auto pkg = makePackage();
        pkg.meshes[0].indices.push_back(0);
        CHECK(contains(pkg.validate(), "multiple of 3"));
    }
    {
        auto pkg = makePackage();
        pkg.meshes[0].indices[0] = 4;
        CHECK(contains(pkg.validate(), "out of range"));
    }
    {
        auto pkg = makePackage();
        pkg.meshes[0].vertices.pop_back();
        CHECK(contains(pkg.validate(), "vertex data"));
    }
    {
        auto pkg = makePackage();
        pkg.skeleton.clear();
        CHECK(contains(pkg.validate(), "no skeleton"));
    }
    {
        auto pkg = makePackage();
        pkg.skeleton[1].parent = 2;
        CHECK(contains(pkg.validate(), "parents must come first"));
    }
    {
        auto pkg = makePackage();
        pkg.meshes[1].skin = 1;
        CHECK(contains(pkg.validate(), "uses skin 1"));
    }
    {
        auto pkg = makePackage();
        pkg.meshes[1].skin = -1;
        CHECK(contains(pkg.validate(), "uses skin -1"));
    }
    {
        auto pkg = makePackage();
        pkg.skins[0].nodeIndices.resize(1);
        pkg.skins[0].inverseBinds.resize(1);
        CHECK(contains(pkg.validate(), "uses bone 1"));
    }
    {
        auto pkg = makePackage();
        pkg.skins[0].nodeIndices[0] = 3;
        CHECK(contains(pkg.validate(), "uses node 3"));
    }
    {
        auto pkg = makePackage();
        pkg.skins[0].inverseBinds.pop_back();
        CHECK(contains(pkg.validate(), "inverse binds"));
    }
    {
        auto pkg = makePackage();
        pkg.skins[0].nodeIndices.assign(kMaxSkinBones + 1, 0);
        pkg.skins[0].inverseBinds.assign(kMaxSkinBones + 1, glm::mat4(1.0f));
        CHECK(contains(pkg.validate(), "the limit is"));
    }
    {
        auto pkg = makePackage();
        pkg.instances[0].material = 7;
        CHECK(contains(pkg.validate(), "uses material 7"));
    }
    {
        auto pkg = makePackage();
        pkg.materials[0].textures[1].texture.embeddedIndex = 1;
        CHECK(contains(pkg.validate(), "embedded texture 1"));
    }
    {
        auto pkg = makePackage();
        pkg.materials[0].textures[0].texture.path.clear();
        CHECK(contains(pkg.validate(), "empty path"));
    }
    {
        auto pkg = makePackage();
        pkg.materials[1].material.clear();
        CHECK(contains(pkg.validate(), "names no material"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].syncMarkers[1].time = 2.0f;
        CHECK(contains(pkg.validate(), "outside the clip"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].syncMarkers[0].time = -0.5f;
        CHECK(contains(pkg.validate(), "outside the clip"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].syncMarkers[1].time = 0.25f;
        CHECK(contains(pkg.validate(), "increasing time order"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].syncMarkers[0].name.clear();
        CHECK(contains(pkg.validate(), "has no name"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].syncMarkers.clear();
        for (uint32_t i = 0; i <= SyncTrack::kMaxEvents; i++) {
            pkg.clips[0].syncMarkers.push_back({ "Step", float(i) * 0.05f });
        }
        CHECK(contains(pkg.validate(), "sync markers, the limit is"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].rootMotion[0].time = 3.0f;
        CHECK(contains(pkg.validate(), "root motion keys are not in time order"));
    }
    {
        auto pkg = makePackage();
        pkg.clips[0].rootMotionSpeed = -1.0f;
        CHECK(contains(pkg.validate(), "root motion speed"));
    }
    {
        auto pkg = makePackage();
        pkg.textures[0].data.pop_back();
        CHECK(contains(pkg.validate(), "embedded texture 0"));
    }
}

void testDeserializeRejectsBadPackages() {
    std::string error;
    auto bytes = makePackage().serialize();

    std::vector<uint8_t> notAPackage = { 'n', 'o', 'p', 'e', 0, 0, 0, 0 };
    CHECK(!ModelPackage::deserialize(notAPackage, error) && contains(error, "not a model package"));

    // Built models keep the .model name, so loading the source by mistake must fail on the magic.
    const std::string source = R"({ "source": "a.gltf", "material": "lit.mat" })";
    CHECK(!ModelPackage::deserialize(std::span(reinterpret_cast<const uint8_t*>(source.data()), source.size()), error)
          && contains(error, "uncompiled .model"));

    auto wrongVersion = bytes;
    wrongVersion[4] = uint8_t(kModelPackageVersion + 1);
    CHECK(!ModelPackage::deserialize(wrongVersion, error) && contains(error, "version"));

    auto truncated = bytes;
    truncated.resize(truncated.size() - 3);
    CHECK(!ModelPackage::deserialize(truncated, error) && contains(error, "truncated"));

    // Unknown chunks are skipped.
    auto withUnknown = bytes;
    const uint8_t unknown[] = { 'X', 'T', 'R', 'A', 2, 0, 0, 0, 0xAB, 0xCD };
    withUnknown.insert(withUnknown.end(), std::begin(unknown), std::end(unknown));
    auto out = ModelPackage::deserialize(withUnknown, error);
    REQUIRE(out);
    CHECK_EQ(out->meshes.size(), 2);
}

// modelc's default material is the engine's lit.mat, so it must declare every parameter modelc writes
// (tools/modelc/README.md); the runtime skips the others with a warning.
void testLitMaterialDeclaresModelParameters() {
    std::string error;
    auto lit = material::MaterialPackage::deserialize(embedded::materials::kMaterialsLit, error);
    REQUIRE(lit && error.empty());
    for (const char* name : { "baseColorMap", "normalMap", "metallicRoughnessMap", "occlusionMap", "emissiveMap",
                              "baseColorFactor", "metallicFactor", "roughnessFactor", "occlusionStrength",
                              "emissiveFactor" }) {
        if (!lit->findParameter(name)) {
            std::cerr << "  lit.mat has no parameter " << name << "\n";
            CHECK(false);
        }
    }
}

}

void runModelTests() {
    ailo::test::run("model/testRoundTrip", testRoundTrip);
    ailo::test::run("model/testIndexWidth", testIndexWidth);
    ailo::test::run("model/testEmptyPackage", testEmptyPackage);
    ailo::test::run("model/testValidate", testValidate);
    ailo::test::run("model/testDeserializeRejectsBadPackages", testDeserializeRejectsBadPackages);
    ailo::test::run("model/testLitMaterialDeclaresModelParameters", testLitMaterialDeclaresModelParameters);
}
