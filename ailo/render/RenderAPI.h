#pragma once

#include <vulkan/vulkan.hpp>
#include <vk_mem_alloc.h>
#include <glm/glm.hpp>

#include <vector>
#include <optional>

#include "Color.h"
#include "render/vulkan/Resources.h"
#include "VulkanDevice.h"
#include "vulkan/Texture.h"
#include "vulkan/DescriptorSet.h"
#include "Program.h"
#include "ResourceContainer.h"
#include "CommandBuffer.h"
#include "DeletionQueue.h"
#include "FrameBufferCache.h"
#include "GpuTimer.h"
#include "PipelineCache.h"
#include "RenderPassCache.h"
#include "SamplerCache.h"
#include "StagePool.h"
#include "SwapChain.h"

namespace ailo {

struct NativeWindow;

class RenderAPI {
public:
    explicit RenderAPI(const VulkanSharedContext* sharedContext = nullptr);
    // Waits for the GPU and destroys every remaining GPU object, then the device unless it was shared.
    // Everything that calls into the RenderAPI (Renderer, GPU assets, ImGuiRenderer) must be gone by then.
    ~RenderAPI();

    RenderAPI(const RenderAPI&) = delete;
    RenderAPI& operator=(const RenderAPI&) = delete;

    bool beginFrame(const SwapChainHandle& swapChain);
    void endFrame();
    void waitIdle();

    // The native window must outlive the swapchain, whose destruction is deferred: before the window goes away, release
    // the swapchain and call waitIdle(). Not allowed inside a frame.
    Unique<gpu::SwapChain> createSwapChain(const NativeWindow& window);
    // A swapchain with no window: its frames acquire and present nothing, and render passes must name an explicit
    // RenderTarget. For offscreen rendering such as OpenXR. Not allowed inside a frame.
    Unique<gpu::SwapChain> createHeadlessSwapChain();

    // Set once per swapchain and kept until replaced; an empty function clears it. Runs inside endFrame(), right after
    // this swapchain's frame was submitted to the graphics queue and before present.
    // Runs on the thread that calls RenderAPI, and must not call into RenderAPI.
    void setFrameScheduledCallback(const SwapChainHandle& swapChain, FrameCallback callback);

    // Buffer management
    Unique<gpu::VertexBufferLayout> createVertexBufferLayout(const VertexInputDescription& description);

    Unique<gpu::Buffer> createBuffer(BufferBinding, uint64_t size, const void* data = nullptr);
    void updateBuffer(const BufferHandle& handle, const void* data, uint64_t size, uint64_t byteOffset = 0);

    // Texture management
    Unique<gpu::Texture> createTexture(TextureType, TextureFormat, TextureUsage, uint32_t width, uint32_t height, uint8_t levels = 1, uint8_t samples = 1,
                                       TextureSwizzle swizzle = {});
    bool supportsTextureFormat(TextureFormat, TextureUsage) const;
    void updateTextureImage(const TextureHandle& handle, const void* data, size_t dataSize,
        uint32_t width = 0, uint32_t height = 0, uint32_t xOffset = 0, uint32_t yOffset = 0,
        uint32_t baseLayer = 0, uint32_t layerCount = 1,
        uint32_t level = 0);
    void generateMipmaps(const TextureHandle& handle);

    Unique<gpu::Texture> importTexture(const gpu::ExternalImageDesc& desc);

    // Descriptor set management
    Unique<gpu::DescriptorSetLayout> createDescriptorSetLayout(const std::vector<DescriptorSetLayoutBinding>& bindings);
    Unique<gpu::DescriptorSet> createDescriptorSet(DescriptorSetLayoutHandle dslh);
    void updateDescriptorSetBuffer(const DescriptorSetHandle& descriptorSet, const BufferHandle& buffer, uint32_t binding, uint64_t offset = 0, uint64_t size = std::numeric_limits<decltype(size)>::max());
    void updateDescriptorSetTexture(const DescriptorSetHandle& descriptorSet, const TextureHandle& texture, uint32_t binding = 0, const SamplerParams& sampler = {});
    // `layers` is the framebuffer layer count; 0 takes the first attachment's layer count. Every attachment must have
    // at least that many layers. With multiview the framebuffer needs a single layer instead.
    Unique<gpu::RenderTarget> createRenderTarget(const PerColorAttachment<TextureHandle>& colors, TextureHandle depth, uint32_t width, uint32_t height, uint8_t samples = 1, uint8_t layers = 0);

    // Program management
    Unique<gpu::Program> createProgram(const ShaderDescription& description);

    // Command recording (call between beginFrame and endFrame)
    void beginRenderPass(const RenderPassDescription& description, const Color& clearColor = Color {0.0f, 0.0f, 0.0f, 1.0f});
    void beginRenderPass(const RenderTargetHandle&, const RenderPassDescription& description, const Color& clearColor = Color {0.0f, 0.0f, 0.0f, 1.0f});
    void endRenderPass();
    void bindPipeline(const PipelineState& state);
    void bindVertexBuffer(const BufferHandle& handle);
    void bindIndexBuffer(const BufferHandle& handle, IndexType indexType);
    void bindDescriptorSet(const DescriptorSetHandle& descriptorSet, uint32_t setIndex, std::initializer_list<uint32_t> dynamicOffsets = { });
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0, int32_t vertexOffset = 0);
    void draw(uint32_t vertexCount, uint32_t firstVertex = 0);
    void setViewport(float x, float y, float width, float height);
    void setScissor(int32_t x, int32_t y, uint32_t width, uint32_t height);

    void beginGpuTimer(std::string_view name);
    void endGpuTimer();
    std::span<const GpuTiming> gpuTimings() const { return m_gpuTimer.timings(); }

    // For code that creates Vulkan objects itself, such as images to import.
    vk::Device getDevice() { return *m_device; }
    vk::PhysicalDevice getPhysicalDevice() { return m_device.physicalDevice(); }

private:
    using Buffer = gpu::Buffer;
    using DescriptorSet = gpu::DescriptorSet;
    using Texture = gpu::Texture;
    using Program = gpu::Program;
    using DescriptorSetLayout = gpu::DescriptorSetLayout;
    using VertexBufferLayout = gpu::VertexBufferLayout;

    static VmaAllocator createAllocator(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device);
    static vk::DescriptorPool createDescriptorPoolS(vk::Device device);

    // Rounds down to a power of two the device supports for both color and depth attachments.
    vk::SampleCountFlagBits clampSampleCount(uint8_t samples) const;

    void collectGarbage();

    void detachInFlight(DescriptorSet& descriptorSet);
    void allocateBuffer(Buffer& buffer, vk::BufferUsageFlags usageFlags, uint64_t numBytes);
    StagePool::Allocation stage(CommandBuffer& commands, const void* data, uint64_t size, vk::DeviceSize alignment = 16);
    void loadFromCpu(CommandBuffer& commands, const Buffer& bufferHandle, const void* data, uint64_t byteOffset, uint64_t numBytes);
    void copyBufferToImage(vk::CommandBuffer commandBuffer, vk::Buffer buffer, vk::DeviceSize bufferOffset, vk::Image image, uint32_t width, uint32_t height, uint32_t xOffset = 0, uint32_t yOffset = 0, uint32_t baseLayer = 0, uint32_t layerCount = 1, uint32_t level = 0);

private:
    // Core Vulkan objects
    VulkanDevice m_device;

    vk::CommandPool m_commandPool;
    CommandsPool m_commands;

    DeletionQueue m_deletionQueue;

    vk::DescriptorPool m_descriptorPool;

    VmaAllocator m_Allocator = nullptr;
    StagePool m_stagePool;
    GpuTimer m_gpuTimer;

    // resources
    ResourceContainer<Buffer> m_buffers;
    ResourceContainer<DescriptorSetLayout> m_descriptorSetLayouts;
    ResourceContainer<DescriptorSet> m_descriptorSets;
    ResourceContainer<Texture> m_textures;
    ResourceContainer<Program> m_programs;
    ResourceContainer<Pipeline> m_graphicsPipelines;
    ResourceContainer<VertexBufferLayout> m_vertexBufferLayouts;
    ResourceContainer<gpu::RenderTarget> m_renderTargets;

    FrameBufferCache m_framebufferCache;
    ResourceContainer<gpu::SwapChain> m_swapChains;
    Shared<gpu::SwapChain> m_currentSwapChain;
    RenderPassCache m_renderPassCache;
    PipelineCache m_pipelineCache;
    SamplerCache m_samplerCache;
    RenderPassState m_currentRenderPassState;
};

} // namespace ailo
