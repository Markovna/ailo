#pragma once

#include <cassert>
#include <functional>
#include <vector>
#include <vulkan/vulkan.hpp>

#include "CommandBuffer.h"
#include "FrameBufferCache.h"
#include "ResourceContainer.h"
#include "VulkanDevice.h"
#include "vulkan/Resources.h"
#include "vulkan/Texture.h"

namespace ailo {

struct NativeWindow;

using FrameCallback = std::function<void()>;

namespace gpu {

class SwapChain : public Resource {
public:
    SwapChain(VulkanDevice& device, FrameBufferCache& framebufferCache, const NativeWindow& window,
              ResourceContainer<Texture>& textures, ResourceContainer<RenderTarget>& renderTargets);
    SwapChain(VulkanDevice& device, FrameBufferCache& framebufferCache,
              ResourceContainer<Texture>& textures, ResourceContainer<RenderTarget>& renderTargets);
    ~SwapChain();

    bool isHeadless() const { return !m_surface; }

    vk::Result acquireNextImage(CommandBuffer& commandBuffer, uint64_t timeout);
    void submit(CommandBuffer& commandBuffer, vk::Queue queue);
    vk::Result present(vk::Queue queue);

    void setFrameScheduledCallback(FrameCallback callback) { m_frameScheduled = std::move(callback); }
    const FrameCallback& getFrameScheduledCallback() const { return m_frameScheduled; }

    const Shared<RenderTarget>& getCurrentRenderTarget() const {
        assert(!isHeadless() && "Headless swapchain has no target: pass an explicit RenderTarget");
        return m_renderTargets[m_currentImageIndex];
    }

private:
    vk::SurfaceFormatKHR getSurfaceFormat() const;
    vk::PresentModeKHR getPresentMode() const;
    static vk::SurfaceTransformFlagBitsKHR getPreTransform(const vk::SurfaceCapabilitiesKHR& capabilities);
    static vk::CompositeAlphaFlagBitsKHR getCompositeAlpha(const vk::SurfaceCapabilitiesKHR& capabilities);

    bool needsRecreate();
    // Returns false if the surface is empty or lost.
    bool recreate();
    void create(const vk::SurfaceCapabilitiesKHR& capabilities, vk::Extent2D extent);
    void destroySwapchain();

private:
    VulkanDevice& m_device;
    FrameBufferCache& m_framebufferCache;
    ResourceContainer<Texture>& m_textures;
    ResourceContainer<RenderTarget>& m_renderTargetContainer;

    vk::UniqueSurfaceKHR m_surface;
    vk::SwapchainKHR m_swapchain;
    vk::Extent2D m_extent;
    std::vector<Shared<RenderTarget>> m_renderTargets;
    uint32_t m_currentImageIndex = 0;
    std::vector<vk::Semaphore> m_renderFinishedSemaphores;
    FrameCallback m_frameScheduled;
};

}

}
