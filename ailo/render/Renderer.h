#pragma once

#include "RenderPrimitive.h"
#include <functional>
#include <string>
#include <vector>

#include "DescriptorSet.h"
#include "MaterialInstance.h"
#include "Mesh.h"
#include "RenderPrep.h"
#include "RendererSettings.h"
#include "RenderScene.h"
#include "Texture.h"
#include "Froxelizer.h"
#include "ShadowMapManager.h"
#include "Uniforms.h"

namespace ailo {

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
  uint64_t sortKey;
};

class Renderer {
public:
  Renderer(RenderAPI*, AssetServer&, AssetStorage<MaterialInstance>&,
           const RendererSettings& settings = {});
  ~Renderer();

  // Records the scene into view.renderTarget. Call between RenderAPI::beginFrame and endFrame.
  void render(RenderScene& scene, const RenderView& view);

  TextureHandle getShadowMapTexture() const { return m_shadowMapTexture; }
  // Read every frame, so it can be tweaked at runtime.
  ShadowSettings& shadowSettings() { return m_settings.shadows; }
  FroxelSettings& froxelSettings() { return m_settings.froxels; }

private:
  using PerObjectUniformBufferData = std::vector<PerObjectUniforms>;

  void prepare(RenderScene& scene, const RenderView& view);
  void prepareView(const RenderScene& scene, const RenderView& view);
  void prepareShadows(const RenderView& view, const glm::vec3& sunDirection);
  void prepareLights(std::span<RenderLight> lights, const RenderView& view, const Frustum& viewFrustum);
  void prepareObjects(std::span<const RenderObject> objects, const glm::mat4& view, const Frustum& frustum, std::span<const Frustum> cascades);
  void uploadFrameData();
  void shadowPass();
  void colorPass();
  void tonemapPass(const RenderTargetHandle& target);

  // Full-screen triangle with a postprocess material, inside the current render pass.
  void drawPostProcess(const MaterialInstance& material);
  void updateHdrTarget(glm::ivec2 extent);

  // Entries of m_perObjectUniformBufferData filled this frame.
  uint32_t m_objectCount = 0;
  PerObjectUniformBufferData m_perObjectUniformBufferData {32};
  PerViewUniforms m_perViewUniformBufferData {};
  std::array<PerViewUniforms, kMaxShadowCascades> m_shadowViewUniformBufferData {};
  std::array<LightUniform, kLightUniformArraySize> m_lightUniformsBufferData {};
  ShadowUniforms m_shadowsUniformsBufferData {};

  Unique<gpu::Buffer> m_objectsUniformBufferHandle;
  Unique<gpu::Buffer> m_viewUniformBufferHandle;
  Unique<gpu::Buffer> m_lightsUniformBufferHandle;
  Unique<gpu::Buffer> m_shadowsUniformBufferHandle;
  Unique<gpu::Buffer> m_froxelBufferHandle;
  Unique<gpu::Buffer> m_recordBufferHandle;
  Unique<gpu::Buffer> m_dummyBonesBuffer;
  std::array<Unique<gpu::Buffer>, kMaxShadowCascades> m_shadowViewUniformBufferHandles;

  Unique<gpu::DescriptorSetLayout> m_viewDescriptorSetLayout;
  Unique<gpu::DescriptorSetLayout> m_objectDescriptorSetLayout;
  DescriptorSet m_objectDescriptorSet;
  DescriptorSet m_viewDescriptorSet;
  std::array<DescriptorSet, kMaxShadowCascades> m_shadowViewDescriptorSets;

  AssetPtr<Texture> m_iblDfgLut;
  AssetPtr<Texture> m_defaultIblSpecular;

  Unique<gpu::Texture> m_shadowMapTexture;
  Unique<gpu::RenderTarget> m_shadowMapRenderTarget;

  Shared<gpu::Texture> m_hdrColor;
  Unique<gpu::Texture> m_hdrDepth;
  Unique<gpu::RenderTarget> m_hdrRenderTarget;

  glm::ivec2 m_hdrExtent{};
  AssetPtr<MaterialInstance> m_tonemapMaterial;

  RendererSettings m_settings;

  std::vector<float> m_lightDistances;
  std::vector<FroxelLight> m_froxelLights;
  Froxelizer m_froxelizer;

  std::vector<RenderData> m_renderData;
  ShadowMapManager m_shadowMapManager;
  RenderAPI* m_renderAPI;
};

}
