struct ViewUniform {
   mat4 projection;
   mat4 projectionInverse;
   mat4 view;
   mat4 viewInverse;
   vec3 lightDirection;
   vec4 lightColorIntensity;

   float iblSpecularMaxLod;
   uint lightCount; // number of used slots in lights[]
   float iblIntensity;
   float exposure;
   vec4 iblSH[9]; // irradiance SH, see LightingPackage.h

   vec4 froxelZParams;
   uvec4 froxelFParams;
   uint flags;
};

struct ShadowCascade {
    mat4 lightFromWorldMatrix;
    vec4 atlasScaleOffset; // cascade tile in the shadow atlas: uv * xy + zw
};

struct LightUniform {
    vec4 positionFalloff;
    vec4 colorIntensity;
    vec3 direction;
    uint type;
    vec2 scaleOffset;
};

struct ObjectUniform {
    mat4 model;
    mat4 modelInverse;
    mat4 modelInverseTranspose;
    uint flags;
};

struct BoneUniform {
    mat4 transform;
};

#define DYNAMIC_LIGHTS_COUNT 256
#define MAX_SHADOW_CASCADES 4
#define SHADOW_FLAG_VISUALIZE_CASCADES 1u
#define MAX_BONES_COUNT 256
#define VIEW_FLAG_VISUALIZE_FROXELS 1u
// Must match Froxelizer::kMaxFroxelCount and kRecordBufferSize.
#define FROXEL_BUFFER_ENTRY_COUNT 4096
#define FROXEL_RECORD_BUFFER_SIZE 16384

const int POINT_LIGHT_TYPE = 0;
const int SPOT_LIGHT_TYPE = 1;

layout (set = 0, binding = 0, std140)
uniform perFrame_view {
    ViewUniform view;
};

layout (set = 0, binding = 1, std140)
uniform perFrame_shadows {
    ShadowCascade cascades[MAX_SHADOW_CASCADES];
    vec4 cascadeSplits; // view-space distance where each cascade ends
    uint cascadeCount;
    float cascadeBlend; // fraction of each cascade cross-faded into the next
    uint shadowFlags;
} shadows;

layout (set = 0, binding = 2, std140)
uniform perFrame_lights {
    LightUniform lights[DYNAMIC_LIGHTS_COUNT];
};

layout (set = 0, binding = 3)
uniform samplerCube iblSpecular;

layout (set = 0, binding = 4)
uniform sampler2D iblDFG;

layout (set = 0, binding = 5)
uniform sampler2DShadow shadowMap;

// [offset << 16 | count] per froxel, four per uvec4.
layout (set = 0, binding = 6, std140)
uniform perFrame_froxels {
    uvec4 froxels[FROXEL_BUFFER_ENTRY_COUNT / 4];
};

// uint8 indices into lights[], sixteen per uvec4.
layout (set = 0, binding = 7, std140)
uniform perFrame_froxelRecords {
    uvec4 froxelRecords[FROXEL_RECORD_BUFFER_SIZE / 16];
};

layout (set = 1, binding = 0, std140)
uniform perObject {
    ObjectUniform object;
};

layout (set = 1, binding = 1, std140)
uniform perObject_bones {
    BoneUniform bones[MAX_BONES_COUNT];
};