#define VMA_IMPLEMENTATION
#include "RenderAPI.h"
#include "vulkan/VulkanUtils.h"
#include "utils/Log.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <format>
#include <numeric>
#include <stdexcept>

#include <vulkan/vulkan_format_traits.hpp>

#include "entt/entity/view.hpp"

namespace ailo {

// Initialization and shutdown

RenderAPI::RenderAPI(const VulkanSharedContext* sharedContext)
    : m_device(sharedContext),
    m_commandPool(m_device->createCommandPool(vk::CommandPoolCreateInfo(vk::CommandPoolCreateFlagBits::eResetCommandBuffer, m_device.graphicsQueueFamilyIndex()))),
    m_commands(*m_device, m_commandPool),
    m_deletionQueue(m_commands),
    m_descriptorPool(createDescriptorPoolS(*m_device)),
    m_Allocator(createAllocator(m_device.instance(), m_device.physicalDevice(), *m_device)),
    m_stagePool(m_Allocator, m_commands),
    m_gpuTimer(*m_device, m_device.physicalDevice(), m_device.graphicsQueueFamilyIndex(), m_commands),
    m_framebufferCache(*m_device, m_deletionQueue),
    m_renderPassCache(*m_device, m_deletionQueue),
    m_pipelineCache(*m_device, m_graphicsPipelines),
    m_samplerCache(*m_device, m_device.physicalDevice(), m_device.enabledFeatures().samplerAnisotropy) {
}

RenderAPI::~RenderAPI() {
    // Destructors must not throw; on device loss there is nothing to wait for, so keep releasing.
    try {
        m_device->waitIdle();
    } catch (const vk::SystemError& e) {
        log::error("RenderAPI: waitIdle failed during destruction: {}", e.what());
    }

    m_currentSwapChain.reset();
    m_currentRenderPassState = {};

    m_framebufferCache.clear();
    m_renderPassCache.clear();
    m_pipelineCache.clear();
    m_samplerCache.clear();

    // Releases what the command buffers acquired.
    m_commands.destroy();

    m_deletionQueue.shutdown();
    m_stagePool.destroy();
    m_gpuTimer.destroy();

    collectGarbage();

    // Whatever is left still has an owner, which must not outlive the RenderAPI.
    m_swapChains.clear();
    m_renderTargets.clear();
    m_graphicsPipelines.clear();
    m_descriptorSets.clear();
    m_buffers.clear();
    m_descriptorSetLayouts.clear();
    m_textures.clear();
    m_programs.clear();
    m_vertexBufferLayouts.clear();

    vmaDestroyAllocator(m_Allocator);

    m_device->destroyDescriptorPool(m_descriptorPool);
    m_device->destroyCommandPool(m_commandPool);
}

// Frame lifecycle

bool RenderAPI::beginFrame(const SwapChainHandle& handle) {
    assert(!m_currentSwapChain && "The previous frame wasn't ended");
    auto swapChain = m_swapChains.share(handle);

    auto& commands = m_commands.get();
    auto result = swapChain->acquireNextImage(commands, UINT64_MAX);

    if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eErrorSurfaceLostKHR) {
        return false;
    }

    if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR) {
        throw std::runtime_error("failed to acquire swap chain image!");
    }

    m_currentSwapChain = std::move(swapChain);
    m_gpuTimer.beginFrame(*commands);
    return true;
}

void RenderAPI::endFrame() {
    assert(m_currentSwapChain && "Not inside a frame");

    auto& commands = m_commands.get();
    m_gpuTimer.endFrame(*commands);

    m_currentSwapChain->submit(commands, m_device.graphicsQueue());

    if (const auto& scheduled = m_currentSwapChain->getFrameScheduledCallback()) {
        scheduled();
    }

    auto result = m_currentSwapChain->present(m_device.graphicsQueue());

    if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR &&
        result != vk::Result::eErrorOutOfDateKHR && result != vk::Result::eErrorSurfaceLostKHR) {
        throw std::runtime_error("failed to present swap chain image!");
    }

    m_currentSwapChain.reset();
    m_commands.next();
    collectGarbage();
}

void RenderAPI::setFrameScheduledCallback(const SwapChainHandle& swapChain, FrameCallback callback) {
    m_swapChains.share(swapChain)->setFrameScheduledCallback(std::move(callback));
}

void RenderAPI::waitIdle() {
    m_device->waitIdle();
    collectGarbage();
}

void RenderAPI::collectGarbage() {
    // TODO: Freeing right after resize deadlocks the iGPU on Windows: its present waits
    // on the window thread, blocked in vkFreeMemory. Delaying release until command buffer
    // reuse avoids it. Will fix it properly when the render gets its own thread.
    // m_commands.gc();

    m_swapChains.collect();

    m_deletionQueue.collect();
    m_stagePool.collect();

    // Holders before what they hold, so what they release is erased in the same pass:
    // render targets -> textures, pipelines -> programs, descriptor sets -> buffers, textures and layouts.
    m_renderTargets.collect();
    m_graphicsPipelines.collect();
    m_descriptorSets.collect();
    m_buffers.collect();
    m_textures.collect();
    m_programs.collect();
    m_descriptorSetLayouts.collect();
    m_vertexBufferLayouts.collect();
}

Unique<gpu::VertexBufferLayout> RenderAPI::createVertexBufferLayout(const VertexInputDescription& description) {
    auto layout = m_vertexBufferLayouts.make();
    auto& vbl = *layout;
    for(size_t i = 0; i < vbl.attributes.size(); i++) {
        if (i < description.attributes.size()) {
            vbl.attributes[i] = description.attributes[i];
            continue;
        }

        vbl.attributes[i].binding = std::numeric_limits<uint32_t>::max();
    }

    for (size_t i = 0; i < description.bindings.size(); i++) {
        vbl.bindings[i] = description.bindings[i];
    }
    vbl.attributesCount = static_cast<uint32_t>(description.attributes.size());
    vbl.bindingsCount = static_cast<uint32_t>(description.bindings.size());

    return layout;
}

VmaAllocator RenderAPI::createAllocator(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device) {
  VmaAllocator allocator;
  VmaVulkanFunctions const funcs {
      .vkGetInstanceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
      .vkGetDeviceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr,
  };
  VmaAllocatorCreateInfo const allocatorInfo {
      // Disable the internal VMA synchronization because the backend is singled threaded.
      // Improve CPU performance when using VMA functions. The backend will guarantee that all
      // access to VMA is done in a thread safe way.
      .flags = VMA_ALLOCATOR_CREATE_EXTERNALLY_SYNCHRONIZED_BIT,
      .physicalDevice = physicalDevice,
      .device = device,
      .pVulkanFunctions = &funcs,
      .instance = instance,
  };
  vmaCreateAllocator(&allocatorInfo, &allocator);
  return allocator;
}

void RenderAPI::allocateBuffer(Buffer& buffer, vk::BufferUsageFlags usageFlags, uint64_t numBytes) {
    VkBufferCreateInfo const bufferInfo {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = numBytes,
        .usage = (VkBufferUsageFlags) (usageFlags | vk::BufferUsageFlagBits::eTransferDst),
    };

    VmaAllocationCreateFlags vmaFlags = 0;

    // TODO: In the case of UMA, the buffers will always be mappable
    // if(isUMA()) {
    //     vmaFlags |= VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    // }

    buffer.size = numBytes;

    VmaAllocationCreateInfo const allocInfo {
        .flags = vmaFlags,
        .usage = VMA_MEMORY_USAGE_AUTO,
        .requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
    };

    VkBuffer vkBuffer;
    VkResult result = vmaCreateBuffer(
        m_Allocator, &bufferInfo, &allocInfo, &vkBuffer, &buffer.vmaAllocation, &buffer.allocationInfo);

    buffer.buffer = vkBuffer;
    buffer.allocator = m_Allocator;
}

Unique<gpu::Buffer> RenderAPI::createBuffer(BufferBinding bufferBinding, uint64_t size, const void* data) {
  auto buffer = m_buffers.make();
  allocateBuffer(*buffer, vkutils::getBufferUsage(bufferBinding), size);
  buffer->binding = bufferBinding;
  if (data != nullptr) {
    auto& commands = m_commands.get();
    loadFromCpu(commands, *buffer, data, 0, size);
    commands.acquire(m_buffers.share(buffer));
  }
  return buffer;
}

void RenderAPI::updateBuffer(const BufferHandle& handle, const void* data, uint64_t size, uint64_t byteOffset) {
    auto buffer = m_buffers.share(handle);
    auto& commands = m_commands.get();
    loadFromCpu(commands, *buffer, data, byteOffset, size);
    commands.acquire(std::move(buffer));
}

Unique<gpu::Texture> RenderAPI::createTexture(TextureType type, TextureFormat format, TextureUsage usage, uint32_t width, uint32_t height, uint8_t levels, uint8_t samples,
                                              TextureSwizzle swizzle) {
    assert(supportsTextureFormat(format, usage) && "The GPU does not support this format (assets built for another target?)");
    assert((swizzle == TextureSwizzle {} ||
            (usage & (TextureUsage::ColorAttachment | TextureUsage::DepthStencilAttachment)) == TextureUsage::None) &&
           "An attachment cannot have a swizzle");
    return m_textures.make(
        *m_device, m_device.physicalDevice(),
        type, vkutils::getFormat(format), levels, width, height,
        vkutils::getTextureUsage(usage),
        (usage & TextureUsage::DepthStencilAttachment) != TextureUsage::None ?
            vk::ImageAspectFlagBits::eDepth : vk::ImageAspectFlagBits::eColor,
        clampSampleCount(samples), uint8_t(1), vkutils::getComponentMapping(swizzle));
}

bool RenderAPI::supportsTextureFormat(TextureFormat format, TextureUsage usage) const {
    using Feature = vk::FormatFeatureFlagBits;
    vk::FormatFeatureFlags required;
    auto has = [&](TextureUsage flag) { return (usage & flag) != TextureUsage::None; };
    if (has(TextureUsage::Sampled)) {
        required |= Feature::eSampledImage;
        // Depth is sampled through comparison samplers, which need no filtering support.
        if (!isDepth(format)) required |= Feature::eSampledImageFilterLinear;
    }
    if (has(TextureUsage::Storage)) required |= Feature::eStorageImage;
    if (has(TextureUsage::ColorAttachment)) required |= Feature::eColorAttachment;
    if (has(TextureUsage::DepthStencilAttachment)) required |= Feature::eDepthStencilAttachment;

    if (isCompressed(format)) {
        const auto& enabled = m_device.enabledFeatures();
        const bool astc = format >= TextureFormat::ASTC_4x4 && format <= TextureFormat::ASTC_8x8_SRGB;
        if (!(astc ? enabled.textureCompressionASTC_LDR : enabled.textureCompressionBC)) return false;
    }

    const auto supported = m_device.getFormatProperties(vkutils::getFormat(format)).optimalTilingFeatures;
    return (supported & required) == required;
}

Unique<gpu::Texture> RenderAPI::importTexture(const gpu::ExternalImageDesc& desc) {
    if (!desc.image || desc.width == 0 || desc.height == 0 || desc.layers == 0 || desc.format == vk::Format::eUndefined) {
        throw std::invalid_argument("importTexture: the image, its format, size and layer count are required");
    }
    return m_textures.make(*m_device, desc);
}

vk::SampleCountFlagBits RenderAPI::clampSampleCount(uint8_t samples) const {
    const auto maxSamples = static_cast<uint8_t>(m_device.getMSAASamples());
    return vkutils::getSampleCount(std::bit_floor(std::clamp<uint8_t>(samples, 1, maxSamples)));
}

void RenderAPI::updateTextureImage(const TextureHandle& handle, const void* data, size_t dataSize,
    uint32_t width, uint32_t height, uint32_t xOffset, uint32_t yOffset,
    uint32_t baseLayer, uint32_t layerCount,
    uint32_t level) {
    auto texturePtr = m_textures.share(handle);
    auto& texture = *texturePtr;

    CommandBuffer& commands = m_commands.get();
    commands.acquire(texturePtr);
    vk::CommandBuffer commandBuffer = *commands;

    // bufferOffset must be a multiple of the texel block size and of 4.
    const vk::DeviceSize alignment = std::lcm<vk::DeviceSize>(4, vk::blockSize(texture.format));
    auto staged = stage(commands, data, dataSize, alignment);

    texture.transitionLayout(commandBuffer, vk::ImageLayout::eTransferDstOptimal);

    if(width == 0) width = texture.width;
    if(height == 0) height = texture.height;

    copyBufferToImage(commandBuffer, staged.buffer, staged.offset, texture.image, width, height, xOffset, yOffset, baseLayer, layerCount, level);

    texture.transitionLayout(commandBuffer, vk::ImageLayout::eShaderReadOnlyOptimal);
}

void RenderAPI::generateMipmaps(const TextureHandle& handle) {
    auto texturePtr = m_textures.share(handle);
    auto& texture = *texturePtr;

    using Feature = vk::FormatFeatureFlagBits;
    [[maybe_unused]] constexpr vk::FormatFeatureFlags blit =
        Feature::eBlitSrc | Feature::eBlitDst | Feature::eSampledImageFilterLinear;
    assert((m_device.getFormatProperties(texture.format).optimalTilingFeatures & blit) == blit &&
           "The GPU cannot generate mipmaps for this format");
    m_commands.get().acquire(texturePtr);

    int32_t width = texture.width;
    int32_t height = texture.height;

    auto oldLayout = texture.getLayout(0);

    uint8_t levelCount = texture.getLevels();
    for (uint32_t level = 1; level < levelCount && (width > 1 || height > 1); level++) {
        int32_t dstWidth = std::max(width >> 1, 1);
        int32_t dstHeight = std::max(height >> 1, 1);

        vk::ImageSubresourceRange srcRange {};
        srcRange.aspectMask = texture.aspect;
        srcRange.baseMipLevel = level - 1;
        srcRange.levelCount = 1u;
        srcRange.baseArrayLayer = 0u;
        srcRange.layerCount = texture.getLayerCount();

        vk::ImageSubresourceRange dstRange = srcRange;
        dstRange.baseMipLevel = level;
        dstRange.levelCount = 1;

        texture.transitionLayout(*m_commands.get(), vk::ImageLayout::eTransferSrcOptimal, srcRange);
        texture.transitionLayout(*m_commands.get(), vk::ImageLayout::eTransferDstOptimal, dstRange);

        vk::ImageBlit blit{};
        blit.srcOffsets[0] = vk::Offset3D{ 0, 0, 0 };
        blit.srcOffsets[1] = vk::Offset3D{ width, height, 1 };
        blit.srcSubresource.aspectMask = srcRange.aspectMask;
        blit.srcSubresource.mipLevel = srcRange.baseMipLevel;
        blit.srcSubresource.baseArrayLayer = srcRange.baseArrayLayer;
        blit.srcSubresource.layerCount = srcRange.layerCount;
        blit.dstOffsets[0] = vk::Offset3D{ 0, 0, 0 };
        blit.dstOffsets[1] = vk::Offset3D{ dstWidth, dstHeight, 1 };
        blit.dstSubresource.aspectMask = dstRange.aspectMask;
        blit.dstSubresource.mipLevel = dstRange.baseMipLevel;
        blit.dstSubresource.baseArrayLayer = dstRange.baseArrayLayer;
        blit.dstSubresource.layerCount = dstRange.layerCount;

        m_commands.get()->blitImage(texture.image, vk::ImageLayout::eTransferSrcOptimal, texture.image, vk::ImageLayout::eTransferDstOptimal, 1, &blit, vk::Filter::eLinear);
        width = dstWidth;
        height = dstHeight;
    }

    texture.transitionLayout(*m_commands.get(), oldLayout);
}

Unique<gpu::DescriptorSetLayout> RenderAPI::createDescriptorSetLayout(const std::vector<DescriptorSetLayoutBinding>& bindings) {
    auto handle = m_descriptorSetLayouts.make();
    auto& descriptorSetLayout = *handle;
    descriptorSetLayout.device = *m_device;

    std::vector<vk::DescriptorSetLayoutBinding> vkBindings;
    vkBindings.resize(bindings.size());
    for(auto i = 0; i < bindings.size(); i++) {
      vkBindings[i].binding = bindings[i].binding;
      vkBindings[i].descriptorType = bindings[i].descriptorType;
      vkBindings[i].stageFlags = bindings[i].stageFlags;
      vkBindings[i].descriptorCount = 1;
    }

    vk::DescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.bindingCount = static_cast<uint32_t>(vkBindings.size());
    layoutInfo.pBindings = vkBindings.data();

    descriptorSetLayout.layout = m_device->createDescriptorSetLayout(layoutInfo);
    for(auto& binding : bindings) {
      if(binding.descriptorType == vk::DescriptorType::eUniformBufferDynamic) {
        descriptorSetLayout.dynamicBindings.set(binding.binding, true);
      }
    }

    return handle;
}

Unique<gpu::DescriptorSet> RenderAPI::createDescriptorSet(DescriptorSetLayoutHandle layoutHandle) {
    return m_descriptorSets.make(*m_device, m_descriptorPool, m_descriptorSetLayouts.share(layoutHandle));
}

void RenderAPI::updateDescriptorSetBuffer(const DescriptorSetHandle& descriptorSetHandle, const BufferHandle& bufferHandle, uint32_t binding, uint64_t offset, uint64_t size) {
    if (!descriptorSetHandle) {
        return;
    }

    auto& descriptorSet = m_descriptorSets.get(descriptorSetHandle);
    if (descriptorSet.getLastUsedSerial() > m_commands.completedSerial()) {
        detachInFlight(descriptorSet);
    }
    descriptorSet.updateBuffer(binding, m_buffers.share(bufferHandle), offset, size);
}

void RenderAPI::updateDescriptorSetTexture(const DescriptorSetHandle& descriptorSetHandle, const TextureHandle& textureHandle, uint32_t binding, const SamplerParams& samplerParams) {
    if(!descriptorSetHandle) {
        return;
    }

    auto& descriptorSet = m_descriptorSets.get(descriptorSetHandle);
    if (descriptorSet.getLastUsedSerial() > m_commands.completedSerial()) {
        detachInFlight(descriptorSet);
    }
    descriptorSet.updateTexture(binding, m_textures.share(textureHandle), m_samplerCache.getOrCreate(samplerParams));
}


Unique<gpu::RenderTarget> RenderAPI::createRenderTarget(const PerColorAttachment<TextureHandle>& colors, TextureHandle depth, uint32_t width, uint32_t height, uint8_t samples, uint8_t layers) {
    auto renderTarget = m_renderTargets.make();
    renderTarget->width = width;
    renderTarget->height = height;
    renderTarget->samples = clampSampleCount(samples);

    if (layers == 0) {
        auto first = std::ranges::find_if(colors, [](const TextureHandle& h) { return bool(h); });
        const TextureHandle firstAttachment = first != colors.end() ? *first : depth;
        layers = firstAttachment ? m_textures.get(firstAttachment).getLayerCount() : 1;
    }
    renderTarget->layers = layers;

    // Stand-ins get the render target's layer count, so they cover every layer rendered to.
    auto createMsaaTexture = [&](const Texture& texture, vk::ImageUsageFlags usage) -> Shared<Texture> {
        return m_textures.make(*m_device, m_device.physicalDevice(), TextureType::Texture2D, texture.format, 1,
            width, height, usage | vk::ImageUsageFlagBits::eTransientAttachment, texture.aspect, renderTarget->samples,
            layers);
    };

    for (uint32_t i = 0; i < colors.size(); i++) {
        if (!colors[i]) {
            continue;
        }
        auto color = m_textures.share(colors[i]);
        assert(color->getSamples() == vk::SampleCountFlagBits::e1);
        assert(color->getLayerCount() >= layers && "A color attachment has fewer layers than the render target");
        if (renderTarget->samples != vk::SampleCountFlagBits::e1) {
            renderTarget->colors[i] = createMsaaTexture(*color, vk::ImageUsageFlagBits::eColorAttachment);
            renderTarget->resolve[i] = std::move(color);
        } else {
            renderTarget->colors[i] = std::move(color);
        }
    }

    if (depth) {
        auto depthTexture = m_textures.share(depth);
        assert(depthTexture->getLayerCount() >= layers && "The depth attachment has fewer layers than the render target");
        // Depth isn't resolved: a single-sampled depth texture gets a multisampled stand-in and is never written.
        if (depthTexture->getSamples() != renderTarget->samples) {
            assert(depthTexture->getSamples() == vk::SampleCountFlagBits::e1);
            depthTexture = createMsaaTexture(*depthTexture, vk::ImageUsageFlagBits::eDepthStencilAttachment);
        }
        renderTarget->depth = std::move(depthTexture);
    }
    return renderTarget;
}

void RenderAPI::bindDescriptorSet(const DescriptorSetHandle& descriptorSetHandle, uint32_t setIndex, std::initializer_list<uint32_t> dynamicOffsets) {
  auto pipelineLayout = m_pipelineCache.pipelineLayout();
  assert(descriptorSetHandle);
  auto descriptorSetPtr = m_descriptorSets.share(descriptorSetHandle);
  auto& descriptorSet = *descriptorSetPtr;

  std::array<uint32_t, 32> dynamicOffsetsArray { };
  assert(dynamicOffsets.size() <= dynamicOffsetsArray.size());
  std::copy(dynamicOffsets.begin(), dynamicOffsets.end(), dynamicOffsetsArray.begin());

  const vk::DescriptorSet vkDescriptorSet = descriptorSet.getHandle();
  auto& commands = m_commands.get();
  commands->bindDescriptorSets(
        vk::PipelineBindPoint::eGraphics,
        pipelineLayout,
        setIndex,
        1,
        &vkDescriptorSet,
        static_cast<uint32_t>(dynamicOffsets.size()),
        dynamicOffsetsArray.data()
    );

    const uint64_t serial = m_commands.currentSerial();
    descriptorSet.setLastUsedSerial(serial);

    // The set only references what is written into it now; a later update can replace a binding while these
    // commands are in flight. Acquire the current contents so they outlive this command buffer regardless.
    const auto& boundResources = descriptorSet.getBoundResources();
    for (uint32_t binding = 0; binding < boundResources.size(); binding++) {
        auto& resource = boundResources[binding];
        if (!resource) continue;

        if (descriptorSet.isBufferBinding(binding)) {
            static_cast<Buffer*>(resource.get())->lastReadSerial = serial;
        }
        commands.acquire(resource);
    }
    commands.acquire(std::move(descriptorSetPtr));
}

Unique<gpu::Program> RenderAPI::createProgram(const ShaderDescription& description) {
    return m_programs.make(*m_device, description);
}

void RenderAPI::beginRenderPass(const RenderPassDescription& description, const Color& clearColor) {
    assert(m_currentSwapChain && "Not inside a frame");
    beginRenderPass(m_currentSwapChain->getCurrentRenderTarget().getHandle(), description, clearColor);
}

void RenderAPI::beginRenderPass(const RenderTargetHandle& rth, const RenderPassDescription& description,
    const Color& clearColor) {
    m_currentRenderPassState = {};
    m_currentRenderPassState.renderTarget = m_renderTargets.share(rth);
    auto& rt = *m_currentRenderPassState.renderTarget;

    gpu::FrameBufferFormat fbFormat {};
    gpu::FrameBufferImageView fbImageView {};

    CommandBuffer& commandBuffer = m_commands.get();
    commandBuffer.acquire(m_currentRenderPassState.renderTarget);

    for (size_t i = 0; i < rt.colors.size(); i++) {
        if (rt.colors[i]) {
            fbFormat.color[i] = rt.colors[i]->format;
            fbImageView.color[i] = rt.colors[i]->imageView;

            rt.colors[i]->transitionLayout(*commandBuffer, vk::ImageLayout::eColorAttachmentOptimal);
        }

        if (rt.resolve[i]) {
            fbFormat.hasResolve[i] = true;
            fbImageView.resolve[i] = rt.resolve[i]->imageView;

            rt.resolve[i]->transitionLayout(*commandBuffer, vk::ImageLayout::eColorAttachmentOptimal);
        }
    }
    fbFormat.samples = rt.samples;

    if (rt.depth) {
        fbFormat.depth = rt.depth->format;
        fbImageView.depth = rt.depth->imageView;

        rt.depth->transitionLayout(*commandBuffer, vk::ImageLayout::eDepthStencilAttachmentOptimal);
    }

    auto& renderPass = m_renderPassCache.getOrCreate(description, fbFormat);
    auto& frameBuffer = m_framebufferCache.getOrCreate(renderPass, fbFormat, fbImageView, rt.width, rt.height, rt.layers);

    m_pipelineCache.bindRenderPass(renderPass, fbFormat);

    vk::Extent2D extent { rt.width, rt.height };
    vk::Rect2D rect { { 0, 0 }, extent};

    vk::RenderPassBeginInfo renderPassInfo{};
    renderPassInfo.renderPass = renderPass;
    renderPassInfo.framebuffer = frameBuffer;
    renderPassInfo.renderArea = rect;

    std::array<vk::ClearValue, 2 * fbImageView.color.size() + 1> clearValues;
    uint32_t clearValuesCount = 0;
    const vk::ClearColorValue clearColorValue { clearColor.r, clearColor.g, clearColor.b, clearColor.a };
    for (size_t i = 0; i < fbImageView.color.size(); i++) {
        if (fbImageView.color[i] != VK_NULL_HANDLE) {
            clearValues[clearValuesCount++].color = clearColorValue;
        }
    }
    for (size_t i = 0; i < fbImageView.resolve.size(); i++) {
        if (fbImageView.resolve[i] != VK_NULL_HANDLE) {
            clearValues[clearValuesCount++].color = clearColorValue;
        }
    }
    const vk::ClearDepthStencilValue depthStencilClearValue { 1.0f, 0 };
    clearValues[clearValuesCount++].depthStencil = depthStencilClearValue;
    renderPassInfo.clearValueCount = clearValuesCount;
    renderPassInfo.pClearValues = clearValues.data();

    commandBuffer->beginRenderPass(renderPassInfo, vk::SubpassContents::eInline);

    vk::Viewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    commandBuffer->setViewport(0, 1, &viewport);

    vk::Rect2D scissor {{0, 0}, extent };
    commandBuffer->setScissor(0, 1, &scissor);
}

void RenderAPI::endRenderPass() {
    auto& commands = m_commands.get();
    commands->endRenderPass();

    if (auto renderTarget = m_currentRenderPassState.renderTarget) {
        for (size_t i = 0; i < renderTarget->colors.size(); i++) {
            if (renderTarget->colors[i] && (renderTarget->colors[i]->getUsage() & vk::ImageUsageFlagBits::eSampled)) {
                renderTarget->colors[i]->transitionLayout(*commands, vk::ImageLayout::eShaderReadOnlyOptimal);
            }
            if (renderTarget->resolve[i] && (renderTarget->resolve[i]->getUsage() & vk::ImageUsageFlagBits::eSampled)) {
                renderTarget->resolve[i]->transitionLayout(*commands, vk::ImageLayout::eShaderReadOnlyOptimal);
            }
        }

        if (renderTarget->depth && (renderTarget->depth->getUsage() & vk::ImageUsageFlagBits::eSampled)) {
            renderTarget->depth->transitionLayout(*commands, vk::ImageLayout::eShaderReadOnlyOptimal);
        }
    }

    m_currentRenderPassState = {};
}

void RenderAPI::bindPipeline(const PipelineState& state) {
    m_pipelineCache.bindProgram(m_programs.share(state.program));

    if (state.vertexBufferLayout) {
        auto& vertexLayout = m_vertexBufferLayouts.get(state.vertexBufferLayout);
        m_pipelineCache.bindVertexLayout(vertexLayout);
    } else {
        m_pipelineCache.bindVertexLayout({});
    }
}

void RenderAPI::bindVertexBuffer(const BufferHandle& handle) {
    auto buffer = m_buffers.share(handle);
    vk::Buffer vertexBuffers[] = {buffer->buffer};
    vk::DeviceSize offsets[] = {0};
    auto& commands = m_commands.get();
    commands->bindVertexBuffers(0, 1, vertexBuffers, offsets);
    buffer->lastReadSerial = m_commands.currentSerial();
    commands.acquire(std::move(buffer));
}

void RenderAPI::bindIndexBuffer(const BufferHandle& handle, IndexType indexType) {
    auto buffer = m_buffers.share(handle);
    assert(buffer->binding == BufferBinding::INDEX);
    auto& commands = m_commands.get();
    commands->bindIndexBuffer(buffer->buffer, 0, vkutils::getIndexType(indexType));
    buffer->lastReadSerial = m_commands.currentSerial();
    commands.acquire(std::move(buffer));
}

void RenderAPI::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset) {
    auto& commands = m_commands.get();
    auto pipeline = m_pipelineCache.getOrCreate();
    assert(pipeline);

    commands->bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline);
    commands->drawIndexed(indexCount, instanceCount, firstIndex, vertexOffset, 0);
    commands.acquire(std::move(pipeline));
}

void RenderAPI::draw(uint32_t vertexCount, uint32_t firstVertex) {
    auto& commands = m_commands.get();
    auto pipeline = m_pipelineCache.getOrCreate();
    assert(pipeline);

    commands->bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline);
    commands->draw(vertexCount, 1, firstVertex, 0);
    commands.acquire(std::move(pipeline));
}

void RenderAPI::setViewport(float x, float y, float width, float height) {
    vk::Viewport viewport{x, y, width, height, 0.0f, 1.0f};
    auto& commands = m_commands.get();
    commands->setViewport(0, 1, &viewport);
}

void RenderAPI::setScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) {
    vk::Rect2D scissor{{x, y}, {width, height}};
    auto& commands = m_commands.get();
    commands->setScissor(0, 1, &scissor);
}

void RenderAPI::beginGpuTimer(std::string_view name) {
    m_gpuTimer.begin(*m_commands.get(), name);
}

void RenderAPI::endGpuTimer() {
    m_gpuTimer.end(*m_commands.get());
}

// Swapchain management

Unique<gpu::SwapChain> RenderAPI::createSwapChain(const NativeWindow& window) {
    assert(!m_currentSwapChain && "Not allowed inside a frame");
    return m_swapChains.make(m_device, m_framebufferCache, window, m_textures, m_renderTargets);
}

Unique<gpu::SwapChain> RenderAPI::createHeadlessSwapChain() {
    assert(!m_currentSwapChain && "Not allowed inside a frame");
    return m_swapChains.make(m_device, m_framebufferCache, m_textures, m_renderTargets);
}

vk::DescriptorPool RenderAPI::createDescriptorPoolS(vk::Device device) {
    std::array poolSizes {
        vk::DescriptorPoolSize {vk::DescriptorType::eUniformBuffer, 500 },
        vk::DescriptorPoolSize {vk::DescriptorType::eUniformBufferDynamic, 500 },
        vk::DescriptorPoolSize {vk::DescriptorType::eCombinedImageSampler, 500 }
    };
    vk::DescriptorPoolCreateInfo poolInfo{};
    poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = 1000;
    poolInfo.flags |= vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet;

    return device.createDescriptorPool(poolInfo);
}

void RenderAPI::copyBufferToImage(vk::CommandBuffer commandBuffer, vk::Buffer buffer, vk::DeviceSize bufferOffset, vk::Image image,
    uint32_t width, uint32_t height, uint32_t xOffset, uint32_t yOffset,
    uint32_t baseLayer, uint32_t layerCount,
    uint32_t level) {
    vk::BufferImageCopy region{};
    region.bufferOffset = bufferOffset;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
    region.imageSubresource.mipLevel = level;
    region.imageSubresource.baseArrayLayer = baseLayer;
    region.imageSubresource.layerCount = layerCount;
    region.imageOffset = vk::Offset3D{static_cast<int32_t>(xOffset), static_cast<int32_t>(yOffset), 0};
    region.imageExtent = vk::Extent3D{width, height, 1};

    commandBuffer.copyBufferToImage(buffer, image, vk::ImageLayout::eTransferDstOptimal, 1, &region);
}

StagePool::Allocation RenderAPI::stage(CommandBuffer& commands, const void* data, uint64_t size, vk::DeviceSize alignment) {
    // The pool tags the memory with the serial being recorded, which must be the one the copy goes into.
    assert(commands.serial() == m_commands.currentSerial());

    auto allocation = m_stagePool.allocate(size, alignment);
    memcpy(allocation.mapping, data, size);
    m_stagePool.flush(allocation, size);
    return allocation;
}

void RenderAPI::detachInFlight(DescriptorSet& descriptorSet) {
    Shared<DescriptorSet> detached = m_descriptorSets.make(*m_device, m_descriptorPool, descriptorSet.getLayout());
    detached->copyFrom(descriptorSet);
    descriptorSet.swap(*detached);

    m_commands.get().acquire(std::move(detached));
}

void getReadBarrierAccessAndStage(BufferBinding bufferBinding, VkAccessFlags& access, VkPipelineStageFlags& stage) {
  if (bufferBinding == BufferBinding::UNIFORM) {
    access = VK_ACCESS_SHADER_READ_BIT;
    stage = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  } else if (bufferBinding == BufferBinding::VERTEX) {
    access = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
    stage = VK_PIPELINE_STAGE_VERTEX_INPUT_BIT;
  } else if (bufferBinding == BufferBinding::INDEX) {
    access = VK_ACCESS_INDEX_READ_BIT;
    stage = VK_PIPELINE_STAGE_VERTEX_INPUT_BIT;
  }

}

void RenderAPI::loadFromCpu(CommandBuffer& commands, const Buffer& bufferHandle, const void* data, uint64_t byteOffset, uint64_t numBytes) {
  vk::CommandBuffer commandBuffer = *commands;

  auto staged = stage(commands, data, numBytes);

  VkAccessFlags srcAccess = 0;
  VkPipelineStageFlags srcStage = 0;
  getReadBarrierAccessAndStage(bufferHandle.binding, srcAccess, srcStage);

  // The copy must not overwrite data that earlier commands may still read: reads recorded into this command buffer,
  // or into a submitted one the GPU hasn't finished. A buffer that was never read, or whose readers have all
  // completed, needs no barrier. Earlier writes are already ordered by the barrier that follows every copy.
  if (bufferHandle.lastReadSerial > m_commands.completedSerial()) {
    const vk::BufferMemoryBarrier barrier(vk::AccessFlags(srcAccess), vk::AccessFlagBits::eTransferWrite,
                                          vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
                                          bufferHandle.buffer, byteOffset, numBytes);
    commandBuffer.pipelineBarrier(vk::PipelineStageFlags(srcStage), vk::PipelineStageFlagBits::eTransfer, {}, {},
                                  barrier, {});
  }

  commandBuffer.copyBuffer(staged.buffer, bufferHandle.buffer, vk::BufferCopy(staged.offset, byteOffset, numBytes));

  const vk::AccessFlags dstAccessMask = vk::AccessFlagBits::eTransferWrite | vk::AccessFlags(srcAccess);
  const vk::PipelineStageFlags dstStageMask = vk::PipelineStageFlagBits::eTransfer | vk::PipelineStageFlags(srcStage);

  const vk::BufferMemoryBarrier barrier(vk::AccessFlagBits::eTransferWrite, dstAccessMask,
                                        vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
                                        bufferHandle.buffer, byteOffset, numBytes);
  commandBuffer.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, dstStageMask, {}, {}, barrier, {});
}

} // namespace ailo
