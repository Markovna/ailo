#pragma once

#include "RenderPrimitive.h"
#include <functional>
#include <string>
#include <vector>

#include "Color.h"
#include "common/move_only_function.h"
#include "Renderable.h"
#include "Froxelizer.h"
#include "ShadowMapManager.h"
#include "render/lighting/LightingPackage.h"

namespace ailo {

struct PerViewUniforms {
  alignas(16) glm::mat4 projection;
  alignas(16) glm::mat4 projectionInverse;
  alignas(16) glm::mat4 view;
  alignas(16) glm::mat4 viewInverse;

  glm::vec3 lightDirection;
  float __padding0;
  glm::vec4 lightColorIntensity;

  float iblSpecularMaxLod;
  uint32_t lightCount;
  float iblIntensity;
  float exposure;
  glm::vec4 iblSH[lighting::kIrradianceSHCount];

  // Froxel lookup
  glm::vec4 froxelZParams;
  glm::uvec4 froxelFParams;
  uint32_t flags;
  uint32_t __padding1;
  uint32_t __padding2;
  uint32_t __padding3;
};
static_assert(sizeof(PerViewUniforms) % 16 == 0, "std140 rounds the struct up to 16 bytes");

enum class ViewFlags : uint32_t {
  None = 0,
  VisualizeFroxels = 1 << 0
};

static_assert(Froxelizer::kMaxFroxelCount == 4096 && Froxelizer::kRecordBufferSize == 16384,
              "must match FROXEL_BUFFER_ENTRY_COUNT and FROXEL_RECORD_BUFFER_SIZE in common_uniforms.glsl");

struct ShadowCascadeUniform {
  alignas(16) glm::mat4 lightFromWorld;
  // Cascade tile in the atlas: uv * xy + zw.
  glm::vec4 atlasScaleOffset;
};

enum class ShadowFlags : uint32_t {
  None = 0,
  VisualizeCascades = 1 << 0
};

struct ShadowUniforms {
  ShadowCascadeUniform cascades[kMaxShadowCascades];
  // View-space distance where each cascade ends.
  glm::vec4 cascadeSplits;
  uint32_t cascadeCount;
  float cascadeBlend;
  uint32_t flags;
  float __padding0;
};
static_assert(kMaxShadowCascades <= 4, "cascadeSplits holds one split per vec4 component");

struct LightUniform {
  glm::vec4 lightPositionFalloff;
  glm::vec4 lightColorIntensity;
  glm::vec3 direction;
  uint32_t type; // 0-point, 1-spot
  glm::vec2 scaleOffset; // spot light only
  float __padding0;
  float __padding1;
};

struct alignas(64) PerObjectUniforms {
  alignas(16) glm::mat4 model = glm::mat4(1);
  alignas(16) glm::mat4 modelInverse = glm::mat4(1);
  alignas(16) glm::mat4 modelInverseTranspose = glm::mat4(1);
  uint32_t flags;
};

enum class ObjectFlags : uint32_t {
  None = 0,
  SkinningEnabled = 1 << 0
};

struct BonesUniform {
  constexpr static uint32_t kMaxBones = 256;
  struct Bone {
    glm::mat4 transform;
  };

  Bone bones[kMaxBones];
};

struct Skybox;
struct SceneLighting;

struct ViewInfo {
  // Rendering resolution. May differ from the swapchain's, to which the result is scaled.
  glm::ivec2 extent = glm::ivec2(0);
  glm::mat4 projection = glm::mat4(1.0f);
  glm::mat4 view = glm::mat4(1.0f);
  float nearPlane = 0.1f;
  float farPlane = 1000.0f;
  float exposure = 1.0f;
  const Skybox* skybox = nullptr;
  const SceneLighting* lighting = nullptr;
  // Where the final image goes. Left empty, the swapchain's current image is used; a headless swapchain needs one.
  RenderTargetHandle renderTarget {};
};

struct RendererSettings {
  // Resolution of one cascade; the atlas is kShadowAtlasTiles times larger on each side.
  uint32_t shadowMapSize = 1024;
  uint8_t msaaSamples = 1;
  ShadowSettings shadows;
  FroxelSettings froxels;
  Color clearColor { 0.1f, 0.1f, 0.3f, 1.0f };
};

enum class DescriptorSetBindingPoints : uint8_t {
  PER_VIEW        = 0,
  PER_RENDERABLE  = 1,
  PER_MATERIAL    = 2
};

enum class PerViewDescriptorBindings {
  FRAME_UNIFORMS = 0,
  SHADOWS = 1,
  LIGHTS = 2,
  IBL_SPECULAR_MAP = 3,
  IBL_DFG_LUT = 4,
  SHADOW_MAP = 5,
  FROXELS = 6,
  FROXEL_RECORDS = 7
};

enum class PerObjectDescriptorBindings {
  OBJECT_UNIFORMS = 0,
  BONE_UNIFORMS = 1
};

class DescriptorSetLayoutBindings {
public:
  static const std::vector<DescriptorSetLayoutBinding>& perView() {
    static std::vector<DescriptorSetLayoutBinding> bindings {
      {
        .binding = std::to_underlying(PerViewDescriptorBindings::FRAME_UNIFORMS),
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment
      },
    {
        .binding = std::to_underlying(PerViewDescriptorBindings::SHADOWS),
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment
      },
    {
        .binding = std::to_underlying(PerViewDescriptorBindings::LIGHTS),
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment
      },
      {
        .binding = std::to_underlying(PerViewDescriptorBindings::IBL_SPECULAR_MAP),
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .stageFlags = vk::ShaderStageFlagBits::eFragment | vk::ShaderStageFlagBits::eVertex
      },
      {
        .binding = std::to_underlying(PerViewDescriptorBindings::IBL_DFG_LUT),
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .stageFlags = vk::ShaderStageFlagBits::eFragment | vk::ShaderStageFlagBits::eVertex
      },
      {
        .binding = std::to_underlying(PerViewDescriptorBindings::SHADOW_MAP),
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .stageFlags = vk::ShaderStageFlagBits::eFragment
      },
      {
        .binding = std::to_underlying(PerViewDescriptorBindings::FROXELS),
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .stageFlags = vk::ShaderStageFlagBits::eFragment
      },
      {
        .binding = std::to_underlying(PerViewDescriptorBindings::FROXEL_RECORDS),
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .stageFlags = vk::ShaderStageFlagBits::eFragment
      }
    };
    return bindings;
  }

    static const std::vector<DescriptorSetLayoutBinding>& perObject() {
        static std::vector<DescriptorSetLayoutBinding> bindings {
            {
              .binding = std::to_underlying(PerObjectDescriptorBindings::OBJECT_UNIFORMS),
              .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
              .stageFlags = vk::ShaderStageFlagBits::eVertex
            },
            {
              .binding = std::to_underlying(PerObjectDescriptorBindings::BONE_UNIFORMS),
              .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
              .stageFlags = vk::ShaderStageFlagBits::eVertex
            }
        };
        return bindings;
    }
};

class Scene;

template<typename... Cs>
class Query;

template<typename... Cs>
struct Exclude;

struct RenderData {
  ProgramHandle colorProgram;
  ProgramHandle depthProgram;
  VertexBufferLayoutHandle vertexBufferLayout;
  DescriptorSetHandle objectDescriptorSet;
  uint32_t objectBufferOffset;
  const MaterialInstance* materialInstance;
  BufferHandle indexBuffer;
  IndexType indexType;
  BufferHandle vertexBuffer;
  uint32_t indexCount;
  uint32_t indexOffset;
  // Bit 0: inside the camera frustum; bit 1 + i: inside shadow cascade i.
  uint32_t visibility;
  // Draw order of the color pass: opaque front to back, then blended back to front.
  uint64_t sortKey;
};

class Renderer {
public:
  using OverlayPass = move_only_function<void(const RenderTargetHandle&)>;

  Renderer(RenderAPI*, AssetServer&, AssetStorage<MaterialInstance>&,
           const RendererSettings& settings = {});
  ~Renderer();

  // Renders into camera.renderTarget if it's set, otherwise into the swapchain's current image.
  void render(const Unique<gpu::SwapChain>& swapChain, Scene& scene, Query<Renderable> renderables, const ViewInfo& camera);

  // Passes recorded after the scene passes, in registration order (e.g. UI). Each pass begins its own render pass
  // on the given target.
  void addOverlayPass(OverlayPass pass);

  bool beginFrame(const SwapChainHandle& swapChain);
  void prepare(Scene& scene, Query<Renderable>& renderables, const ViewInfo& camera);
  void prepareShadows(const ViewInfo& camera, const glm::vec3& lightDirection);
  void shadowPass();
  void colorPass();
  void tonemapPass(const RenderTargetHandle& target);
  void endFrame();

  TextureHandle getShadowMapTexture() const { return m_shadowMapTexture; }
  // Read every frame, so it can be tweaked at runtime.
  ShadowSettings& shadowSettings() { return m_settings.shadows; }
  FroxelSettings& froxelSettings() { return m_settings.froxels; }

private:
  using PerObjectUniformBufferData = std::vector<PerObjectUniforms>;

  void drawSkybox();
  // Full-screen triangle with a postprocess material, inside the current render pass.
  void drawPostProcess(const MaterialInstance& material);
  void updateHdrTarget(glm::ivec2 extent);

  PerObjectUniformBufferData m_perObjectUniformBufferData {32};
  PerViewUniforms m_perViewUniformBufferData {};
  std::array<PerViewUniforms, kMaxShadowCascades> m_shadowViewUniformBufferData {};
  std::array<LightUniform, kLightUniformArraySize> m_lightUniformsBufferData {};
  ShadowUniforms m_shadowsUniformsBufferData {};

  Unique<gpu::Buffer> m_objectsUniformBufferHandle;
  Unique<gpu::Buffer> m_viewUniformBufferHandle;
  std::array<Unique<gpu::Buffer>, kMaxShadowCascades> m_shadowViewUniformBufferHandles;
  Unique<gpu::Buffer> m_lightsUniformBufferHandle;
  Unique<gpu::Buffer> m_shadowsUniformBufferHandle;
  Unique<gpu::DescriptorSetLayout> m_viewDescriptorSetLayout;
  Unique<gpu::DescriptorSetLayout> m_objectDescriptorSetLayout;
  Unique<gpu::DescriptorSet> m_viewDescriptorSet;
  std::array<Unique<gpu::DescriptorSet>, kMaxShadowCascades> m_shadowViewDescriptorSets;
  Unique<gpu::DescriptorSet> m_objectDescriptorSet;
  bool m_objectDescriptorSetDirty = true;
  AssetPtr<Texture> m_iblDfgLut;
  AssetPtr<Texture> m_defaultIblSpecular;
  TextureHandle m_iblSpecularMap;

  Unique<gpu::Texture> m_shadowMapTexture;
  Unique<gpu::RenderTarget> m_shadowMapRenderTarget;

  Shared<gpu::Texture> m_hdrColor;
  Unique<gpu::Texture> m_hdrDepth;
  Unique<gpu::RenderTarget> m_hdrRenderTarget;
  glm::ivec2 m_hdrExtent;
  AssetPtr<MaterialInstance> m_tonemapMaterial;

  AssetPtr<MaterialInstance> m_skyboxMaterial;
  AssetPtr<Mesh> m_skyboxMesh;
  TextureHandle m_skyboxTexture;
  bool m_drawSkybox = false;
  uint32_t m_skyboxObjectBufferOffset = 0;

  RendererSettings m_settings;
  std::vector<OverlayPass> m_overlayPasses;

  Unique<gpu::Buffer> m_dummyBonesBuffer;

  struct VisibleLight {
    LightUniform uniform;
    FroxelLight froxel;
    float distance;
  };
  std::vector<VisibleLight> m_visibleLights;
  std::vector<FroxelLight> m_froxelLights;
  Froxelizer m_froxelizer;
  Unique<gpu::Buffer> m_froxelBufferHandle;
  Unique<gpu::Buffer> m_recordBufferHandle;

  std::vector<RenderData> m_renderData;
  ShadowMapManager m_shadowMapManager;
  RenderAPI* m_renderAPI;
};

}
