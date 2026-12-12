#include "Renderer.h"

#include <algorithm>
#include <span>

#include "DefaultAssetFactory.h"
#include "IndirectLight.h"
#include "Mesh.h"
#include "embedded/shaders.h"
#include "MaterialInstance.h"
#include "SwapChain.h"
#include "utils/Log.h"
#include <glm/gtc/matrix_transform.hpp>

#include "ShadowMapManager.h"
#include "common/Frustum.h"

namespace ailo {

static constexpr SamplerParams kClampToEdgeSampler {
  .wrapS = SamplerWrapMode::CLAMP_TO_EDGE,
  .wrapT = SamplerWrapMode::CLAMP_TO_EDGE,
  .wrapR = SamplerWrapMode::CLAMP_TO_EDGE,
};

// Hardware depth comparison; linear filtering blends the four nearest comparison results (2x2 PCF).
static constexpr SamplerParams kShadowSampler {
  .wrapS = SamplerWrapMode::CLAMP_TO_EDGE,
  .wrapT = SamplerWrapMode::CLAMP_TO_EDGE,
  .wrapR = SamplerWrapMode::CLAMP_TO_EDGE,
  .compareMode = SamplerCompareMode::COMPARE_TO_TEXTURE,
  .compareFunc = CompareOp::LessEqual,
};

static_assert(kLightUniformArraySize <= Froxelizer::kMaxLightCount, "froxel records hold uint8 light indices");

LightUniform toLightUniform(const RenderLight& light) {
  const glm::vec4 positionFalloff(light.position, 1.0f / (light.radius * light.radius));
  const glm::vec4 colorIntensity(light.color, light.intensity);
  if (light.type == RenderLight::Type::Point) {
    return {
      .lightPositionFalloff = positionFalloff,
      .lightColorIntensity = colorIntensity,
      .type = 0,
    };
  }

  const float outer = clampSpotAngle(light.outerAngle);
  const float inner = std::min(clampSpotAngle(light.innerAngle), outer);
  const float cosOuter = glm::cos(outer);
  const float scale = 1.0f / std::max(1.0f / 1024.0f, glm::cos(inner) - cosOuter);
  return {
    .lightPositionFalloff = positionFalloff,
    .lightColorIntensity = colorIntensity,
    .direction = light.direction,
    .type = 1,
    .scaleOffset = { scale, -cosOuter * scale },
  };
}

Renderer::Renderer(RenderAPI* renderApi, AssetServer& server, AssetStorage<MaterialInstance>& materialInstances, const RendererSettings& settings)
  : m_settings(settings), m_shadowMapManager(), m_renderAPI(renderApi) {
  m_defaultIblSpecular = server.load<Texture>(textures::kBlackCube);

  m_iblDfgLut = server.load<Texture>(textures::kDfgLut);

  auto backend = m_renderAPI;
  m_viewUniformBufferHandle = backend->createBuffer(BufferBinding::UNIFORM, sizeof(m_perViewUniformBufferData));
  m_shadowsUniformBufferHandle = backend->createBuffer(BufferBinding::UNIFORM, sizeof(m_shadowsUniformsBufferData));
  m_lightsUniformBufferHandle = backend->createBuffer(BufferBinding::UNIFORM, sizeof(m_lightUniformsBufferData));
  m_froxelBufferHandle = backend->createBuffer(BufferBinding::UNIFORM, Froxelizer::kMaxFroxelCount * sizeof(uint32_t));
  m_recordBufferHandle = backend->createBuffer(BufferBinding::UNIFORM, Froxelizer::kRecordBufferSize);
  m_viewDescriptorSetLayout = backend->createDescriptorSetLayout(DescriptorSetLayoutBindings::perView());
  m_objectDescriptorSetLayout = backend->createDescriptorSetLayout(DescriptorSetLayoutBindings::perObject());
  m_viewDescriptorSet = DescriptorSet(*backend, m_viewDescriptorSetLayout);

  m_viewDescriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::FRAME_UNIFORMS), m_viewUniformBufferHandle);
  m_viewDescriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::SHADOWS), m_shadowsUniformBufferHandle);
  m_viewDescriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::LIGHTS), m_lightsUniformBufferHandle);
  m_viewDescriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::FROXELS), m_froxelBufferHandle);
  m_viewDescriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::FROXEL_RECORDS), m_recordBufferHandle);

  m_viewDescriptorSet.setTexture(*backend, std::to_underlying(PerViewDescriptorBindings::IBL_DFG_LUT), m_iblDfgLut->getHandle(), kClampToEdgeSampler);
  m_viewDescriptorSet.setTexture(*backend, std::to_underlying(PerViewDescriptorBindings::IBL_SPECULAR_MAP), m_defaultIblSpecular->getHandle());

  for (size_t i = 0; i < kMaxShadowCascades; i++) {
    auto& buffer = m_shadowViewUniformBufferHandles[i];
    auto& descriptorSet = m_shadowViewDescriptorSets[i];
    buffer = backend->createBuffer(BufferBinding::UNIFORM, sizeof(PerViewUniforms));
    descriptorSet = DescriptorSet(*backend, m_viewDescriptorSetLayout);
    descriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::FRAME_UNIFORMS), buffer);
    descriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::SHADOWS), m_shadowsUniformBufferHandle);
    descriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::LIGHTS), m_lightsUniformBufferHandle);
    descriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::FROXELS), m_froxelBufferHandle);
    descriptorSet.setBuffer(*backend, std::to_underlying(PerViewDescriptorBindings::FROXEL_RECORDS), m_recordBufferHandle);
  }

  m_skyboxMaterial = MaterialInstance::create(materialInstances, server, *m_renderAPI, server.load<Material>(materials::kSkybox));
  m_skyboxMesh = server.load<Mesh>(meshes::kFullScreenTriangle);

  m_dummyBonesBuffer = backend->createBuffer(BufferBinding::UNIFORM, sizeof(BonesUniform));

  m_tonemapMaterial = MaterialInstance::create(materialInstances, server, *m_renderAPI, server.load<Material>(materials::kTonemap));

  const uint32_t tileSize = m_settings.shadowMapSize;
  const uint32_t atlasSize = tileSize * kShadowAtlasTiles;

  m_shadowMapTexture = backend->createTexture(
      TextureType::Texture2D, TextureFormat::DEPTH32F,
      TextureUsage::Sampled | TextureUsage::DepthStencilAttachment,
      atlasSize, atlasSize);

  m_shadowMapRenderTarget = backend->createRenderTarget({}, m_shadowMapTexture, atlasSize, atlasSize);

  m_viewDescriptorSet.setTexture(*backend, std::to_underlying(PerViewDescriptorBindings::SHADOW_MAP), m_shadowMapTexture, kShadowSampler);

  m_objectDescriptorSet = DescriptorSet(*backend, m_objectDescriptorSetLayout);
}

Renderer::~Renderer() = default;

void Renderer::render(const Unique<gpu::SwapChain>& swapChain, RenderScene& scene, const RenderView& view) {
  if (!beginFrame(swapChain)) {
    return;
  }

  const RenderTargetHandle target = view.renderTarget ? view.renderTarget : swapChain->getRenderTarget();

  prepare(scene, view);
  updateHdrTarget(view.extent);
  shadowPass();
  colorPass();
  tonemapPass(target);

  for (auto& pass : m_overlayPasses) {
    pass(target);
  }

  endFrame();
}

void Renderer::addOverlayPass(OverlayPass pass) {
  m_overlayPasses.push_back(std::move(pass));
}

bool Renderer::beginFrame(const SwapChainHandle& swapChain) {
  return m_renderAPI->beginFrame(swapChain);
}

void Renderer::shadowPass() {
  RenderAPI* backend = m_renderAPI;

  const uint32_t tileSize = m_settings.shadowMapSize;

  RenderPassDescription shadowPassDesc {};
  shadowPassDesc.depth = { vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore };

  backend->beginRenderPass(m_shadowMapRenderTarget, shadowPassDesc);

  PipelineState pipelineState {};

  for (uint32_t cascade = 0; cascade < m_shadowsUniformsBufferData.cascadeCount; cascade++) {
    const int32_t x = static_cast<int32_t>(cascade % kShadowAtlasTiles * tileSize);
    const int32_t y = static_cast<int32_t>(cascade / kShadowAtlasTiles * tileSize);
    backend->setViewport(static_cast<float>(x), static_cast<float>(y), static_cast<float>(tileSize), static_cast<float>(tileSize));
    backend->setScissor(x, y, tileSize, tileSize);

    for (const RenderData& renderData : m_renderData) {
      if (!renderData.depthProgram || !(renderData.visibility & visibleInCascade(cascade))) {
        continue;
      }

      pipelineState.program = renderData.depthProgram;
      pipelineState.vertexBufferLayout = renderData.vertexBufferLayout;
      backend->bindPipeline(pipelineState);

      backend->bindDescriptorSet(m_shadowViewDescriptorSets[cascade], std::to_underlying(DescriptorSetBindingPoints::PER_VIEW));
      backend->bindDescriptorSet(
        renderData.objectDescriptorSet,
        std::to_underlying(DescriptorSetBindingPoints::PER_RENDERABLE),
        { renderData.objectBufferOffset, 0 });

      // The alpha test reads the material's textures and threshold
      if (isMaskedSortKey(renderData.sortKey)) {
        renderData.materialInstance->bind(*backend);
      }

      backend->bindIndexBuffer(renderData.indexBuffer, renderData.indexType);
      backend->bindVertexBuffer(renderData.vertexBuffer);

      backend->drawIndexed(renderData.indexCount, 1, renderData.indexOffset);
    }
  }

  backend->endRenderPass();
}

void Renderer::colorPass() {
  RenderAPI* backend = m_renderAPI;

  RenderPassDescription renderPass {};
  renderPass.color[0] = { .load = vk::AttachmentLoadOp::eClear, .store = vk::AttachmentStoreOp::eStore };
  renderPass.depth = { .load = vk::AttachmentLoadOp::eClear, .store = vk::AttachmentStoreOp::eDontCare };

  const auto& clearColor = m_settings.clearColor;
  backend->beginRenderPass(m_hdrRenderTarget, renderPass, clearColor);

  PipelineState pipelineState {};

  const auto draw = [&](std::span<const RenderData> entries) {
    for (const RenderData& renderData : entries) {
      if (!renderData.colorProgram || !(renderData.visibility & kVisibleInView)) {
        continue;
      }

      pipelineState.program = renderData.colorProgram;
      pipelineState.vertexBufferLayout = renderData.vertexBufferLayout;

      backend->bindPipeline(pipelineState);

      backend->bindDescriptorSet(m_viewDescriptorSet, std::to_underlying(DescriptorSetBindingPoints::PER_VIEW));
      backend->bindDescriptorSet(
        renderData.objectDescriptorSet,
        std::to_underlying(DescriptorSetBindingPoints::PER_RENDERABLE),
        { renderData.objectBufferOffset, 0 });

      renderData.materialInstance->bind(*backend);

      backend->bindIndexBuffer(renderData.indexBuffer, renderData.indexType);
      backend->bindVertexBuffer(renderData.vertexBuffer);
      backend->drawIndexed(renderData.indexCount, 1, renderData.indexOffset);
    }
  };

  // m_renderData is sorted with the blended entries last; they composite over the opaque scene and the sky.
  const auto firstBlended = std::ranges::partition_point(m_renderData,
    [](const RenderData& r) { return !isBlendedSortKey(r.sortKey); });
  const std::span<const RenderData> all(m_renderData);
  const auto opaqueCount = static_cast<size_t>(firstBlended - m_renderData.begin());

  draw(all.first(opaqueCount));
  drawSkybox();
  draw(all.subspan(opaqueCount));

  backend->endRenderPass();
}

namespace {

RenderPassDescription tonemapPassDescription() {
  RenderPassDescription renderPass {};
  renderPass.color[0] = { .load = vk::AttachmentLoadOp::eDontCare, .store = vk::AttachmentStoreOp::eStore };
  return renderPass;
}
}

void Renderer::tonemapPass(const RenderTargetHandle& target) {
  RenderAPI* backend = m_renderAPI;
  m_tonemapMaterial->commit(*backend);
  backend->beginRenderPass(target, tonemapPassDescription());
  drawPostProcess(*m_tonemapMaterial);
  backend->endRenderPass();
}

void Renderer::drawPostProcess(const MaterialInstance& material) {
  auto program = material.getMaterial().getProgram(material::Variant {});
  if (!program) {
    return;
  }

  RenderAPI* backend = m_renderAPI;
  backend->bindPipeline(PipelineState { .program = program });
  backend->bindDescriptorSet(m_viewDescriptorSet, std::to_underlying(DescriptorSetBindingPoints::PER_VIEW));
  material.bind(*backend);
  backend->draw(3);
}

void Renderer::updateHdrTarget(glm::ivec2 extent) {
  RenderAPI* backend = m_renderAPI;

  if (m_hdrRenderTarget && extent == m_hdrExtent) {
    return;
  }
  m_hdrExtent = extent;

  const uint8_t samples = m_settings.msaaSamples;
  m_hdrColor = backend->createTexture(TextureType::Texture2D, TextureFormat::RGBA16F,
    TextureUsage::ColorAttachment | TextureUsage::Sampled, extent.x, extent.y);
  m_hdrDepth = backend->createTexture(TextureType::Texture2D, TextureFormat::DEPTH32F,
    TextureUsage::DepthStencilAttachment | TextureUsage::Transient, extent.x, extent.y, 1, samples);

  PerColorAttachment<TextureHandle> colors {};
  colors[0] = m_hdrColor;
  m_hdrRenderTarget = backend->createRenderTarget(colors, m_hdrDepth, extent.x, extent.y, samples);

  m_tonemapMaterial->setParameter("color", m_hdrColor, kClampToEdgeSampler);
}

void Renderer::drawSkybox() {
  if (!m_drawSkybox) {
    return;
  }

  auto program = m_skyboxMaterial->getMaterial().getProgram(material::Variant {});
  if (!program) {
    return;
  }

  RenderAPI* backend = m_renderAPI;
  backend->bindPipeline(PipelineState {
    .program = program,
    .vertexBufferLayout = m_skyboxMesh->vertexBuffer.getLayout(),
  });
  backend->bindDescriptorSet(m_viewDescriptorSet, std::to_underlying(DescriptorSetBindingPoints::PER_VIEW));
  backend->bindDescriptorSet(m_objectDescriptorSet, std::to_underlying(DescriptorSetBindingPoints::PER_RENDERABLE),
    { m_skyboxObjectBufferOffset, 0 });
  m_skyboxMaterial->bind(*backend);
  backend->bindIndexBuffer(m_skyboxMesh->indexBuffer.getHandle(), m_skyboxMesh->indexBuffer.getIndexType());
  backend->bindVertexBuffer(m_skyboxMesh->vertexBuffer.getBuffer());
  const auto& face = m_skyboxMesh->faces.front();
  backend->drawIndexed(face.indexCount, 1, face.indexOffset);
}

void Renderer::endFrame() {
  m_renderAPI->endFrame();
}

void Renderer::prepare(RenderScene& scene, const RenderView& view) {
  prepareView(scene, view);
  prepareShadows(view, scene.sunDirection);

  Frustum frustum = Frustum(view.projection * view.view);
  const auto cascades = m_shadowMapManager.cascades();
  std::array<Frustum, kMaxShadowCascades> cascadesFrustum;
  for (size_t i = 0; i < cascades.size(); i++) {
    cascadesFrustum[i] = Frustum(cascades[i].viewProjection);
  }

  prepareLights(scene.lights, view, frustum);
  prepareObjects(scene.objects, view.view, frustum, { cascadesFrustum.data(), cascades.size() });
  prepareSkybox(scene.skybox);
  uploadFrameData();
}

void Renderer::prepareView(const RenderScene& scene, const RenderView& view) {
  m_perViewUniformBufferData.projection = view.projection;
  m_perViewUniformBufferData.projectionInverse = inverse(view.projection);
  m_perViewUniformBufferData.view = view.view;
  m_perViewUniformBufferData.viewInverse = inverse(view.view);
  m_perViewUniformBufferData.lightColorIntensity = glm::vec4(scene.sunColor, scene.sunIntensity);
  m_perViewUniformBufferData.iblIntensity = scene.iblIntensity;
  m_perViewUniformBufferData.exposure = view.exposure;
  m_perViewUniformBufferData.lightDirection = -scene.sunDirection;
  const IndirectLight* indirectLight = scene.indirectLight;
  const Texture& iblSpecular = indirectLight ? *indirectLight->reflections : *m_defaultIblSpecular;
  m_perViewUniformBufferData.iblSpecularMaxLod = static_cast<float>(iblSpecular.getLevels() - 1);
  for (size_t i = 0; i < lighting::kIrradianceSHCount; i++) {
    m_perViewUniformBufferData.iblSH[i] = glm::vec4(indirectLight ? indirectLight->irradianceSH[i] : glm::vec3(0.0f), 0.0f);
  }

  m_viewDescriptorSet.setTexture(*m_renderAPI, std::to_underlying(PerViewDescriptorBindings::IBL_SPECULAR_MAP), iblSpecular.getHandle());
}

void Renderer::prepareLights(std::span<RenderLight> lights, const RenderView& view, const Frustum& viewFrustum) {
  const glm::vec3 cameraPosition(m_perViewUniformBufferData.viewInverse[3]);
  const auto lightCount = static_cast<uint32_t>(
    selectVisibleLights(lights, viewFrustum, cameraPosition, m_lightUniformsBufferData.size(), m_lightDistances));

  m_froxelLights.clear();
  for (uint32_t i = 0; i < lightCount; i++) {
    const RenderLight& light = lights[i];
    m_lightUniformsBufferData[i] = toLightUniform(light);
    m_froxelLights.push_back(toFroxelLight(light));
  }
  m_perViewUniformBufferData.lightCount = lightCount;

  m_froxelizer.prepare(glm::uvec2(glm::max(view.extent, glm::ivec2(0))), view.projection, m_settings.froxels);
  m_froxelizer.froxelize(m_froxelLights, view.view);
  const FroxelParams froxelParams = m_froxelizer.params();
  m_perViewUniformBufferData.froxelZParams = froxelParams.zParams;
  m_perViewUniformBufferData.froxelFParams = froxelParams.fParams;
  m_perViewUniformBufferData.flags = m_settings.froxels.visualize ? std::to_underlying(ViewFlags::VisualizeFroxels) : 0u;
}

void Renderer::prepareObjects(std::span<const RenderObject> objects, const glm::mat4& view, const Frustum& frustum, std::span<const Frustum> cascades) {
  auto& backend = *m_renderAPI;

  // One extra slot for the skybox's (identity) object uniforms.
  const size_t slotCount = objects.size() + 1;

  if (slotCount > m_perObjectUniformBufferData.size() || !m_objectsUniformBufferHandle) {
    m_perObjectUniformBufferData.resize(std::max(slotCount, m_perObjectUniformBufferData.size()));

    m_objectsUniformBufferHandle = backend.createBuffer(BufferBinding::UNIFORM, m_perObjectUniformBufferData.size() * sizeof(PerObjectUniforms));
  }

  m_objectDescriptorSet.setBuffer(backend, std::to_underlying(PerObjectDescriptorBindings::OBJECT_UNIFORMS),
    m_objectsUniformBufferHandle, 0, sizeof(PerObjectUniforms));
  m_objectDescriptorSet.setBuffer(backend, std::to_underlying(PerObjectDescriptorBindings::BONE_UNIFORMS),
    m_dummyBonesBuffer, 0, sizeof(BonesUniform));

  m_renderData.clear();
  m_renderData.reserve(slotCount * 2);

  m_objectCount = 0;
  for (const RenderObject& object : objects) {
    const bool skinned = object.skinned();
    const Mesh* mesh = object.mesh;
    const glm::mat4& model = object.model;

    const Aabb bounds = skinned ? Aabb {} : mesh->bounds.transformed(model);
    const uint32_t visibility = computeVisibility(bounds, object.castShadows, skinned, frustum, cascades);
    if (!visibility) continue;
    const glm::vec3 center = skinned ? glm::vec3(model[3]) : bounds.center();

    const uint32_t objectIndex = m_objectCount++;
    auto& uniformBufferData = m_perObjectUniformBufferData[objectIndex];
    uniformBufferData.model = model;
    uniformBufferData.modelInverse = inverse(uniformBufferData.model);
    uniformBufferData.modelInverseTranspose = transpose(uniformBufferData.modelInverse);
    uniformBufferData.flags = skinned ? std::to_underlying(ObjectFlags::SkinningEnabled) : 0u;

    material::Variant variant {};
    if (skinned) variant.key |= material::Variant::SKINNING;
    if (object.receiveShadows) variant.key |= material::Variant::SHADOWS;

    const float viewDepth = -(view * glm::vec4(center, 1.0f)).z;

    for (size_t i = 0; i < mesh->faces.size(); i++) {
      auto& [indexOffset, indexCount] = mesh->faces[i];
      const auto& instance = object.materials[i];
      if (!instance) {
        log::error("Renderable {}: face {} has no material instance, skipped", object.debugId, i);
        continue;
      }
      instance->commit(backend);

      const Material& material = instance->getMaterial();

      auto& entry = m_renderData.emplace_back();

      // TODO(render-extraction phase 3): bones move to a renderer-owned arena and this goes away.
      if (skinned) {
        DescriptorSet& objectDescriptor = *object.boneDescriptorSet;
        if (!objectDescriptor) {
          objectDescriptor = DescriptorSet(backend, m_objectDescriptorSetLayout);
        }
        objectDescriptor.setBuffer(backend, std::to_underlying(PerObjectDescriptorBindings::OBJECT_UNIFORMS),
          m_objectsUniformBufferHandle, 0, sizeof(PerObjectUniforms));
        objectDescriptor.setBuffer(backend, std::to_underlying(PerObjectDescriptorBindings::BONE_UNIFORMS),
          object.boneBuffer, 0, sizeof(BonesUniform));

        entry.objectDescriptorSet = objectDescriptor;
      }
      else {
        entry.objectDescriptorSet = m_objectDescriptorSet;
      }

      entry.objectBufferOffset = objectIndex * sizeof(PerObjectUniforms);
      entry.colorProgram = material.getProgram(variant);
      entry.depthProgram = object.castShadows && !material.isBlended()
        ? material.getProgram(material::Variant::depth(variant)) : ProgramHandle {};
      entry.vertexBufferLayout = mesh->vertexBuffer.getLayout();
      entry.materialInstance = instance.get();
      entry.indexBuffer = mesh->indexBuffer.getHandle();
      entry.indexType = mesh->indexBuffer.getIndexType();
      entry.vertexBuffer = mesh->vertexBuffer.getBuffer();
      entry.indexCount = indexCount;
      entry.indexOffset = indexOffset;
      entry.visibility = visibility;
      entry.sortKey = makeSortKey(material.getBlendingMode(), viewDepth);
    }
  }

  std::ranges::sort(m_renderData, {}, &RenderData::sortKey);
}

void Renderer::prepareSkybox(const AssetPtr<Texture>* skybox) {
  m_drawSkybox = skybox != nullptr;
  if (!m_drawSkybox) {
    return;
  }

  // prepareObjects reserved this slot.
  auto& uniformBufferData = m_perObjectUniformBufferData[m_objectCount];
  uniformBufferData = PerObjectUniforms {};
  uniformBufferData.flags = 0;
  m_skyboxObjectBufferOffset = m_objectCount * sizeof(PerObjectUniforms);
  m_objectCount++;

  const AssetPtr<Texture>& cubemap = *skybox;
  if (cubemap->getHandle() != m_skyboxTexture) {
    m_skyboxTexture = cubemap->getHandle();
    m_skyboxMaterial->setParameter("skybox", cubemap, SamplerParams {});
  }
  m_skyboxMaterial->commit(*m_renderAPI);
}

void Renderer::uploadFrameData() {
  auto& backend = *m_renderAPI;

  for (uint32_t i = 0; i < m_shadowsUniformsBufferData.cascadeCount; i++) {
    backend.updateBuffer(m_shadowViewUniformBufferHandles[i], &m_shadowViewUniformBufferData[i], sizeof(PerViewUniforms));
  }
  backend.updateBuffer(m_viewUniformBufferHandle, &m_perViewUniformBufferData, sizeof(m_perViewUniformBufferData));
  backend.updateBuffer(m_shadowsUniformBufferHandle, &m_shadowsUniformsBufferData, sizeof(m_shadowsUniformsBufferData));
  backend.updateBuffer(m_lightsUniformBufferHandle, m_lightUniformsBufferData.data(), sizeof(m_lightUniformsBufferData));
  if (const auto froxels = m_froxelizer.froxelBuffer(); !froxels.empty()) {
    backend.updateBuffer(m_froxelBufferHandle, froxels.data(), froxels.size_bytes());
  }
  if (const auto records = m_froxelizer.recordBuffer(); !records.empty()) {
    backend.updateBuffer(m_recordBufferHandle, records.data(), records.size_bytes());
  }
  if (m_objectCount > 0) {
    backend.updateBuffer(m_objectsUniformBufferHandle, m_perObjectUniformBufferData.data(), m_objectCount * sizeof(PerObjectUniforms));
  }
}

void Renderer::prepareShadows(const RenderView& view, const glm::vec3& sunDirection) {
  const ShadowSettings& settings = m_settings.shadows;
  m_shadowMapManager.update(view, sunDirection, settings, m_settings.shadowMapSize);
  const auto cascades = m_shadowMapManager.cascades();

  auto& uniforms = m_shadowsUniformsBufferData;
  uniforms.cascadeCount = static_cast<uint32_t>(cascades.size());
  uniforms.cascadeBlend = std::clamp(settings.blendFraction, 0.0f, 1.0f);
  uniforms.flags = settings.visualizeCascades ? std::to_underlying(ShadowFlags::VisualizeCascades) : 0u;
  uniforms.cascadeSplits = glm::vec4(0.0f);

  constexpr float kTileScale = 1.0f / kShadowAtlasTiles;
  for (size_t i = 0; i < cascades.size(); i++) {
    const ShadowCascade& cascade = cascades[i];
    uniforms.cascadeSplits[static_cast<glm::length_t>(i)] = cascade.splitFar;
    uniforms.cascades[i].lightFromWorld = cascade.viewProjection;
    uniforms.cascades[i].atlasScaleOffset = glm::vec4(
      kTileScale, kTileScale,
      static_cast<float>(i % kShadowAtlasTiles) * kTileScale,
      static_cast<float>(i / kShadowAtlasTiles) * kTileScale);

    PerViewUniforms& cascadeView = m_shadowViewUniformBufferData[i];
    cascadeView.projection = cascade.projection;
    cascadeView.projectionInverse = inverse(cascade.projection);
    cascadeView.view = cascade.view;
    cascadeView.viewInverse = inverse(cascade.view);
    cascadeView.lightDirection = -sunDirection;
  }
}
}
