#include "Renderer.h"

#include <algorithm>
#include <bit>
#include <span>

#include <ecs/Scene.h>

#include "app/System.h"

#include "DefaultAssetFactory.h"
#include "Mesh.h"
#include "embedded/shaders.h"
#include "MaterialInstance.h"
#include "Skybox.h"
#include "SwapChain.h"
#include "utils/Log.h"
#include "ecs/Lights.h"
#include "ecs/SceneLighting.h"
#include "ecs/Transform.h"
#include "glm/gtc/constants.hpp"
#include <glm/gtc/matrix_transform.hpp>

#include "Renderable.h"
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

static constexpr uint32_t kVisibleInView = 1u << 0;

static constexpr uint32_t visibleInCascade(uint32_t cascade) {
  return 1u << (cascade + 1);
}

static constexpr uint64_t kSortKeyMasked = 1ull << 62;
static constexpr uint64_t kSortKeyBlended = 1ull << 63;

static uint64_t makeSortKey(material::BlendingMode blending, float viewDepth) {
  const uint32_t depthBits = std::bit_cast<uint32_t>(std::max(viewDepth, 0.0f));
  if (material::isBlended(blending)) return kSortKeyBlended | (UINT32_MAX - depthBits);
  if (blending == material::BlendingMode::Masked) return kSortKeyMasked | depthBits;
  return depthBits;
}

static bool isBlendedSortKey(uint64_t key) {
  return key & kSortKeyBlended;
}

static bool isMaskedSortKey(uint64_t key) {
  return key & kSortKeyMasked;
}

static glm::vec2 getSpotLightScaleOffset(float inner, float outer) {
  float const outerClamped = std::clamp(std::abs(outer), glm::radians(0.5f), glm::half_pi<float>());
  float innerClamped = std::clamp(std::abs(inner), glm::radians(0.5f), glm::half_pi<float>());
  innerClamped = std::min(innerClamped, outerClamped);

  float const cosOuter = glm::cos(outerClamped);
  float const cosInner = glm::cos(innerClamped);
  float const scale = 1.0f / std::max(1.0f / 1024.0f, cosInner - cosOuter);
  float const offset = -cosOuter * scale;

  return { scale, offset };
}

static FroxelLight getSpotFroxelLight(const SpotLight& light, const glm::vec3& position, const glm::vec3& direction) {
  const float outer = std::clamp(std::abs(light.outerAngle), glm::radians(0.5f), glm::half_pi<float>());
  const float cosOuter = glm::cos(outer);
  return {
    .sphere = boundingSphere(light, position, direction),
    .position = position,
    .direction = direction,
    .invSin = 1.0f / glm::sin(outer),
    .cosSquared = cosOuter * cosOuter,
  };
}

static_assert(kLightUniformArraySize <= Froxelizer::kMaxLightCount, "froxel records hold uint8 light indices");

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
  m_viewDescriptorSet = backend->createDescriptorSet(m_viewDescriptorSetLayout);

  backend->updateDescriptorSetBuffer(m_viewDescriptorSet, m_viewUniformBufferHandle, std::to_underlying(PerViewDescriptorBindings::FRAME_UNIFORMS));
  backend->updateDescriptorSetBuffer(m_viewDescriptorSet, m_shadowsUniformBufferHandle, std::to_underlying(PerViewDescriptorBindings::SHADOWS));
  backend->updateDescriptorSetBuffer(m_viewDescriptorSet, m_lightsUniformBufferHandle, std::to_underlying(PerViewDescriptorBindings::LIGHTS));
  backend->updateDescriptorSetBuffer(m_viewDescriptorSet, m_froxelBufferHandle, std::to_underlying(PerViewDescriptorBindings::FROXELS));
  backend->updateDescriptorSetBuffer(m_viewDescriptorSet, m_recordBufferHandle, std::to_underlying(PerViewDescriptorBindings::FROXEL_RECORDS));

  backend->updateDescriptorSetTexture(m_viewDescriptorSet, m_iblDfgLut->getHandle(), std::to_underlying(PerViewDescriptorBindings::IBL_DFG_LUT), kClampToEdgeSampler);
  m_iblSpecularMap = m_defaultIblSpecular->getHandle();
  backend->updateDescriptorSetTexture(m_viewDescriptorSet, m_iblSpecularMap, std::to_underlying(PerViewDescriptorBindings::IBL_SPECULAR_MAP));

  for (size_t i = 0; i < kMaxShadowCascades; i++) {
    auto& buffer = m_shadowViewUniformBufferHandles[i];
    auto& descriptorSet = m_shadowViewDescriptorSets[i];
    buffer = backend->createBuffer(BufferBinding::UNIFORM, sizeof(PerViewUniforms));
    descriptorSet = backend->createDescriptorSet(m_viewDescriptorSetLayout);
    backend->updateDescriptorSetBuffer(descriptorSet, buffer, std::to_underlying(PerViewDescriptorBindings::FRAME_UNIFORMS));
    backend->updateDescriptorSetBuffer(descriptorSet, m_shadowsUniformBufferHandle, std::to_underlying(PerViewDescriptorBindings::SHADOWS));
    backend->updateDescriptorSetBuffer(descriptorSet, m_lightsUniformBufferHandle, std::to_underlying(PerViewDescriptorBindings::LIGHTS));
    backend->updateDescriptorSetBuffer(descriptorSet, m_froxelBufferHandle, std::to_underlying(PerViewDescriptorBindings::FROXELS));
    backend->updateDescriptorSetBuffer(descriptorSet, m_recordBufferHandle, std::to_underlying(PerViewDescriptorBindings::FROXEL_RECORDS));
  }

  m_skyboxMaterial = MaterialInstance::create(materialInstances, server, *m_renderAPI, server.load<Material>(materials::kSkybox));
  m_skyboxMesh = server.load<Mesh>(meshes::kFullScreenTriangle);

  m_dummyBonesBuffer = backend->createBuffer(BufferBinding::UNIFORM, sizeof(BonesUniform));

  m_tonemapMaterial = MaterialInstance::create(materialInstances, server, *m_renderAPI, server.load<Material>(materials::kTonemap));
}

Renderer::~Renderer() = default;

void Renderer::render(const Unique<gpu::SwapChain>& swapChain, Scene& scene, Query<Renderable> renderables, const ViewInfo& camera) {
  if (!beginFrame(swapChain)) {
    return;
  }

  const RenderTargetHandle target = camera.renderTarget ? camera.renderTarget : swapChain->getRenderTarget();

  prepare(scene, renderables, camera);
  updateHdrTarget(camera.extent);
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
  const uint32_t atlasSize = tileSize * kShadowAtlasTiles;

  if (!m_shadowMapTexture) {
    m_shadowMapTexture = backend->createTexture(
        TextureType::Texture2D, TextureFormat::DEPTH32F,
        TextureUsage::Sampled | TextureUsage::DepthStencilAttachment,
        atlasSize, atlasSize);

    backend->updateDescriptorSetTexture(m_viewDescriptorSet, m_shadowMapTexture, std::to_underlying(PerViewDescriptorBindings::SHADOW_MAP), kShadowSampler);
  }

  if (!m_shadowMapRenderTarget) {
    m_shadowMapRenderTarget = backend->createRenderTarget(
        {}, m_shadowMapTexture, atlasSize, atlasSize);
  }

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
// Every pixel is written, so the target isn't cleared.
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

void Renderer::prepare(Scene& scene, Query<Renderable>& renderables, const ViewInfo& camera) {
  auto& backend = *m_renderAPI;

  const SceneLighting* sceneLighting = camera.lighting;
  if (!sceneLighting) {
    static SceneLighting defaultSceneLighting {};
    sceneLighting = &defaultSceneLighting;
  }

  glm::vec3 lightDir = sceneLighting->lightDirection;

  m_perViewUniformBufferData.projection = camera.projection;
  m_perViewUniformBufferData.projectionInverse = inverse(camera.projection);
  m_perViewUniformBufferData.view = camera.view;
  m_perViewUniformBufferData.viewInverse = inverse(camera.view);
  m_perViewUniformBufferData.lightColorIntensity = glm::vec4(sceneLighting->color, sceneLighting->sunIntensity);
  m_perViewUniformBufferData.iblIntensity = sceneLighting->iblIntensity;
  m_perViewUniformBufferData.exposure = camera.exposure;
  m_perViewUniformBufferData.lightDirection = -lightDir;
  const IndirectLight* indirectLight = sceneLighting->indirectLight ? &*sceneLighting->indirectLight : nullptr;
  const Texture& iblSpecular = indirectLight ? *indirectLight->reflections : *m_defaultIblSpecular;
  m_perViewUniformBufferData.iblSpecularMaxLod = static_cast<float>(iblSpecular.getLevels() - 1);
  for (size_t i = 0; i < lighting::kIrradianceSHCount; i++) {
    m_perViewUniformBufferData.iblSH[i] = glm::vec4(indirectLight ? indirectLight->irradianceSH[i] : glm::vec3(0.0f), 0.0f);
  }

  prepareShadows(camera, lightDir);

  const Frustum viewFrustum(camera.projection * camera.view);
  const glm::vec3 cameraPosition(m_perViewUniformBufferData.viewInverse[3]);
  const auto addIfVisible = [&](const FroxelLight& froxel, const LightUniform& uniform) {
    const glm::vec4& sphere = froxel.sphere;
    if (!viewFrustum.intersects(sphere)) return;
    const float distance = std::max(0.0f, glm::length(glm::vec3(sphere) - cameraPosition) - sphere.w);
    m_visibleLights.push_back({ uniform, froxel, distance });
  };

  m_visibleLights.clear();
  for (auto&& [entity, light, tr] : scene.view<PointLight, TransformComponent>().each()) {
    if (scene.registry().all_of<Disabled>(entity)) continue;
    const glm::vec3 position = tr.world().position;
    addIfVisible(FroxelLight { .sphere = boundingSphere(light, position) }, LightUniform {
      .lightPositionFalloff = glm::vec4(position, 1.0f / (light.radius * light.radius)),
      .lightColorIntensity = glm::vec4(light.color, light.intensity),
      .type = 0,
    });
  }

  for (auto&& [entity, light, tr] : scene.view<SpotLight, TransformComponent>().each()) {
    if (scene.registry().all_of<Disabled>(entity)) continue;
    const Transform& world = tr.world();
    const glm::vec3 direction = world.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    addIfVisible(getSpotFroxelLight(light, world.position, direction), LightUniform {
      .lightPositionFalloff = glm::vec4(world.position, 1.0f / (light.radius * light.radius)),
      .lightColorIntensity = glm::vec4(light.color, light.intensity),
      .direction = direction,
      .type = 1,
      .scaleOffset = getSpotLightScaleOffset(light.innerAngle, light.outerAngle),
    });
  }

  // Over the limit, keep the lights closest to the camera.
  if (m_visibleLights.size() > m_lightUniformsBufferData.size()) {
    const auto keep = m_visibleLights.begin() + static_cast<std::ptrdiff_t>(m_lightUniformsBufferData.size());
    std::nth_element(m_visibleLights.begin(), keep, m_visibleLights.end(),
      [](const VisibleLight& a, const VisibleLight& b) { return a.distance < b.distance; });
    m_visibleLights.erase(keep, m_visibleLights.end());
  }

  const auto lightCount = static_cast<uint32_t>(m_visibleLights.size());
  m_froxelLights.clear();
  for (uint32_t i = 0; i < lightCount; i++) {
    m_lightUniformsBufferData[i] = m_visibleLights[i].uniform;
    m_froxelLights.push_back(m_visibleLights[i].froxel);
  }
  m_perViewUniformBufferData.lightCount = lightCount;

  m_froxelizer.prepare(glm::uvec2(glm::max(camera.extent, glm::ivec2(0))), camera.projection, m_settings.froxels);
  m_froxelizer.froxelize(m_froxelLights, camera.view);
  const FroxelParams froxelParams = m_froxelizer.params();
  m_perViewUniformBufferData.froxelZParams = froxelParams.zParams;
  m_perViewUniformBufferData.froxelFParams = froxelParams.fParams;
  m_perViewUniformBufferData.flags = m_settings.froxels.visualize ? std::to_underlying(ViewFlags::VisualizeFroxels) : 0u;

  const Skybox* skybox = camera.skybox;
  m_drawSkybox = skybox && skybox->cubemap;

  // One extra slot for the skybox's (identity) object uniforms.
  size_t meshCount = renderables.view().size() + 1;

  if(meshCount > m_perObjectUniformBufferData.size() || !m_objectsUniformBufferHandle) {
    m_perObjectUniformBufferData.resize(std::max(meshCount, m_perObjectUniformBufferData.size()));

    m_objectsUniformBufferHandle = backend.createBuffer(BufferBinding::UNIFORM, m_perObjectUniformBufferData.size() * sizeof(PerObjectUniforms));
    m_objectDescriptorSetDirty = true;
  }

  if (m_objectDescriptorSetDirty) {
    m_objectDescriptorSet = backend.createDescriptorSet(m_objectDescriptorSetLayout);
    backend.updateDescriptorSetBuffer(m_objectDescriptorSet, m_objectsUniformBufferHandle,
      std::to_underlying(PerObjectDescriptorBindings::OBJECT_UNIFORMS), 0, sizeof(PerObjectUniforms));

    backend.updateDescriptorSetBuffer(m_objectDescriptorSet, m_dummyBonesBuffer,
      std::to_underlying(PerObjectDescriptorBindings::BONE_UNIFORMS), 0, sizeof(BonesUniform));

    for (auto&& [entity, renderable] : renderables.each()) {
      renderable.descriptorSet.reset();
    }

    m_objectDescriptorSetDirty = false;
  }

  m_renderData.clear();
  m_renderData.reserve(meshCount * 2);

  const auto cascades = m_shadowMapManager.cascades();
  std::array<Frustum, kMaxShadowCascades> cascadeFrustums;
  for (size_t i = 0; i < cascades.size(); i++) {
    cascadeFrustums[i] = Frustum(cascades[i].viewProjection);
  }
  const uint32_t visibleEverywhere = visibleInCascade(static_cast<uint32_t>(cascades.size())) - 1u;

  uint32_t objectIndex = 0;
  for(const auto& [entity, renderable] : renderables.each()) {
    if (scene.registry().all_of<Disabled>(entity)) continue;
    const auto tr = scene.tryGet<TransformComponent>(entity);
    const bool skinned = static_cast<bool>(renderable.skin);
    auto mesh = renderable.mesh;
    const glm::mat4 model = tr ? tr->world().toMatrix() : glm::mat4(1.0f);

    // Skinned meshes are never culled: their bind-pose bounds don't follow the animation.
    uint32_t visibility = visibleEverywhere;
    glm::vec3 center(model[3]);
    if (!skinned) {
      const Aabb bounds = mesh->bounds.transformed(model);
      center = bounds.center();
      visibility = viewFrustum.intersects(bounds) ? kVisibleInView : 0u;
      if (renderable.castShadows) {
        for (uint32_t i = 0; i < cascades.size(); i++) {
          if (cascadeFrustums[i].intersects(bounds)) visibility |= visibleInCascade(i);
        }
      }
    }
    if (!visibility) continue;

    auto& uniformBufferData = m_perObjectUniformBufferData[objectIndex];
    uniformBufferData.model = model;
    uniformBufferData.modelInverse = inverse(uniformBufferData.model);
    uniformBufferData.modelInverseTranspose = transpose(uniformBufferData.modelInverse);
    uniformBufferData.flags = skinned ? std::to_underlying(ObjectFlags::SkinningEnabled) : 0u;

    material::Variant variant {};
    if (skinned) variant.key |= material::Variant::SKINNING;
    if (renderable.receiveShadows) variant.key |= material::Variant::SHADOWS;

    const float viewDepth = -(camera.view * glm::vec4(center, 1.0f)).z;

    for(size_t i = 0; i < mesh->faces.size(); i++) {
      auto& [indexOffset, indexCount] = mesh->faces[i];
      auto& instance = renderable.materials[i];
      if (!instance) {
        log::error("Renderable {}: face {} has no material instance, skipped", entt::to_integral(entity), i);
        continue;
      }
      instance->commit(backend);

      const Material& material = instance->getMaterial();

      auto& entry = m_renderData.emplace_back();

      if (skinned) {
        auto& objectDescriptor = renderable.descriptorSet;
        if (!objectDescriptor) {
          objectDescriptor = backend.createDescriptorSet(m_objectDescriptorSetLayout);

          backend.updateDescriptorSetBuffer(
          objectDescriptor, m_objectsUniformBufferHandle,
          std::to_underlying(PerObjectDescriptorBindings::OBJECT_UNIFORMS),
          0, sizeof(PerObjectUniforms));

          backend.updateDescriptorSetBuffer(
            objectDescriptor, renderable.boneBuffer.getHandle(),
            std::to_underlying(PerObjectDescriptorBindings::BONE_UNIFORMS),
            0, sizeof(BonesUniform));
        }

        entry.objectDescriptorSet = objectDescriptor;
      }
      else {
        entry.objectDescriptorSet = m_objectDescriptorSet;
      }

      entry.objectBufferOffset = objectIndex * sizeof(PerObjectUniforms);
      entry.colorProgram = material.getProgram(variant);
      entry.depthProgram = renderable.castShadows && !material.isBlended()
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

    objectIndex++;
  }

  std::ranges::sort(m_renderData, {}, &RenderData::sortKey);

  if (m_drawSkybox) {
    auto& uniformBufferData = m_perObjectUniformBufferData[objectIndex];
    uniformBufferData = PerObjectUniforms {};
    uniformBufferData.flags = 0;
    m_skyboxObjectBufferOffset = objectIndex * sizeof(PerObjectUniforms);
    objectIndex++;

    if (skybox->cubemap->getHandle() != m_skyboxTexture) {
      m_skyboxTexture = skybox->cubemap->getHandle();
      m_skyboxMaterial->setParameter("skybox", skybox->cubemap, SamplerParams {});
    }
    m_skyboxMaterial->commit(backend);
  }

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
  if (objectIndex > 0) {
    backend.updateBuffer(m_objectsUniformBufferHandle, m_perObjectUniformBufferData.data(), objectIndex * sizeof(PerObjectUniforms));
  }

  if (iblSpecular.getHandle() != m_iblSpecularMap) {
    m_iblSpecularMap = iblSpecular.getHandle();
    backend.updateDescriptorSetTexture(m_viewDescriptorSet, m_iblSpecularMap, std::to_underlying(PerViewDescriptorBindings::IBL_SPECULAR_MAP));
  }
}


void Renderer::prepareShadows(const ViewInfo& camera, const glm::vec3& lightDirection) {
  const ShadowSettings& settings = m_settings.shadows;
  m_shadowMapManager.update(camera, lightDirection, settings, m_settings.shadowMapSize);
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

    PerViewUniforms& view = m_shadowViewUniformBufferData[i];
    view.projection = cascade.projection;
    view.projectionInverse = inverse(cascade.projection);
    view.view = cascade.view;
    view.viewInverse = inverse(cascade.view);
    view.lightDirection = -lightDirection;
  }
}
}
