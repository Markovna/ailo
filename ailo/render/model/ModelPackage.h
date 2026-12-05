#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "animation/SyncTrack.h"
#include "render/texture/TexturePackage.h"

namespace ailo::model {

// Bump whenever the binary layout or the meaning of any field changes; packages with another version are rejected.
static constexpr uint32_t kModelPackageVersion = 6;

static constexpr uint32_t kMaxSkinBones = 256;

// Vertices are stored in the layout the engine uploads; the attribute locations are VertexLocation's.
struct StaticVertex {
    glm::vec3 position;
    glm::vec3 color;
    glm::vec2 texCoord;
    glm::vec3 normal;
    glm::vec4 tangent;      // w: bitangent sign
};

struct SkinnedVertex {
    glm::vec3 position;
    glm::vec3 color;
    glm::vec2 texCoord;
    glm::vec3 normal;
    glm::vec4 tangent;
    glm::ivec4 boneIndices; // into the mesh's Skin
    glm::vec4 boneWeights;
};

enum class VertexLayout : uint8_t {
    Static,
    Skinned,
};

uint32_t vertexStride(VertexLayout layout);

struct Mesh {
    VertexLayout layout = VertexLayout::Static;
    int32_t skin = -1;                  // into ModelPackage::skins; -1 for a static mesh
    uint32_t vertexCount = 0;
    std::vector<uint8_t> vertices;      // vertexCount * vertexStride(layout) bytes
    std::vector<uint32_t> indices;      // triangle list; stored 16-bit when fitsUint16Indices
};

// True when every index fits 16 bits (at most 65536 vertices): the package then stores, and the engine uploads,
// 16-bit indices.
bool fitsUint16Indices(const Mesh& mesh);

enum class TextureSource : uint8_t {
    Uri,        // `path` as written in the source model, relative to the model's folder
    Embedded,   // `embeddedIndex` into ModelPackage::textures
    Key,        // `path` is an asset key loaded as is (e.g. a builtin texture)
};

struct TextureRef {
    TextureSource source = TextureSource::Uri;
    std::string path;
    uint32_t embeddedIndex = 0;
};

struct TextureParameter {
    std::string name;
    TextureRef texture;
};

struct FloatParameter {
    std::string name;
    uint32_t components = 1;            // 1: float, 2..4: floatN
    std::array<float, 4> value {};
};

struct Material {
    std::string name;                   // as named in the source model, or the node's name for a node material
    std::string material;               // relative to the model, or a key with a source (engine:/...)
    std::vector<FloatParameter> floats;
    std::vector<TextureParameter> textures;
    std::optional<float> alphaCutoff;
};

struct Instance {
    uint32_t mesh = 0;
    uint32_t material = 0;
    glm::mat4 transform { 1.0f };       // relative to the model's root
};

struct SkeletonNode {
    std::string name;
    int32_t parent = -1;                // earlier in ModelPackage::skeleton, -1 for a root
    glm::mat4 localTransform { 1.0f };
};

struct Skin {
    std::vector<uint32_t> nodeIndices;      // skin bone -> ModelPackage::skeleton
    std::vector<glm::mat4> inverseBinds;    // same order
};

template<typename T>
struct Key {
    float time;                         // seconds
    T value;
};

struct Channel {
    std::string node;
    std::vector<Key<glm::vec3>> positions;
    std::vector<Key<glm::quat>> rotations;
    std::vector<Key<glm::vec3>> scales;
};

// Starts a sync event that lasts until the next marker (animation/SyncTrack.h).
struct SyncMarker {
    std::string name;
    float time = 0.0f;                  // seconds, in [0, duration)
};

// The character's root in the model's space, relative to where it is at the clip's start (animation/RootMotion.h).
struct RootMotionKey {
    float time = 0.0f;                  // seconds
    glm::vec3 position { 0.0f };
    glm::quat rotation { 1.0f, 0.0f, 0.0f, 0.0f };
};

struct Clip {
    std::string name;
    float ticksPerSecond = 25.0f;
    float duration = 0.0f;              // seconds
    std::vector<Channel> channels;
    std::vector<SyncMarker> syncMarkers; // by time, at most SyncTrack::kMaxEvents; none gives one event over the clip
    std::vector<RootMotionKey> rootMotion; // by time; empty if the clip doesn't move the root
    float rootMotionSpeed = 0.0f;       // the distance the root travels over the clip, per second, in model units
};

struct ModelPackage {
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Instance> instances;
    std::vector<SkeletonNode> skeleton; // parent-first; empty if no mesh is skinned
    std::vector<Skin> skins;
    std::vector<Clip> clips;
    std::vector<texture::TexturePackage> textures;

    std::string validate() const;

    std::vector<uint8_t> serialize() const;

    static std::optional<ModelPackage> deserialize(std::span<const uint8_t> data, std::string& error);
};

}
