#pragma once

#include <vulkan/vulkan.hpp>

#include <optional>
#include <vector>

#include "Resources.h"
#include "render/Resource.h"

namespace ailo::gpu {

struct ExternalImageDesc {
    vk::Image image {};
    vk::Format format = vk::Format::eUndefined;
    uint32_t width = 0;
    uint32_t height = 0;
    vk::ImageUsageFlags usage {};
    vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor;
    uint8_t layers = 1;
    vk::SampleCountFlagBits samples = vk::SampleCountFlagBits::e1;
    vk::ImageLayout initialLayout = vk::ImageLayout::eUndefined;
};

class Texture : public Resource {
public:
    Texture() = default;

    Texture(vk::Device device, vk::PhysicalDevice physicalDevice, TextureType type, vk::Format format, uint8_t levels,
        uint32_t width, uint32_t height, vk::ImageUsageFlags usage, vk::ImageAspectFlags aspectFlags,
        vk::SampleCountFlagBits = vk::SampleCountFlagBits::e1, uint8_t layers = 1, vk::ComponentMapping components = {});

    // Wraps an image the engine doesn't own
    Texture(vk::Device device, const ExternalImageDesc&);

    ~Texture();

    void transitionLayout(vk::CommandBuffer, vk::ImageLayout layout, uint32_t baseLevel = 0, uint32_t levelCount = 0);
    void transitionLayout(vk::CommandBuffer, vk::ImageLayout layout, vk::ImageSubresourceRange range);

    vk::ImageLayout getLayout(uint8_t level) const {
        if (level >= m_rangeLayouts.size()) {
            return vk::ImageLayout::eUndefined;
        }

        return m_rangeLayouts[level];
    }

    void setLayout(uint32_t baseLevel, uint32_t levelCount, vk::ImageLayout layout) {
        m_rangeLayouts.resize(baseLevel + levelCount, vk::ImageLayout::eUndefined);
        for (uint32_t i = baseLevel; i < baseLevel + levelCount; i++) {
            m_rangeLayouts[i] = layout;
        }
    }

    void setLayout(uint8_t level, vk::ImageLayout layout) {
        m_rangeLayouts.resize(level + 1, vk::ImageLayout::eUndefined);
        m_rangeLayouts[level] = layout;
    }

    uint8_t getLayerCount() const { return m_layerCount; }

    vk::SampleCountFlagBits getSamples() const { return m_samples; }

    // A 2D view of one array layer, for rendering into a single layer. Only array textures have them.
    vk::ImageView getLayerView(uint32_t layer) const {
        return layer < m_layerViews.size() ? m_layerViews[layer] : vk::ImageView {};
    }

    bool ownsImage() const { return m_ownsImage; }

    vk::Image image {};
    vk::DeviceMemory memory {};
    // The whole image: 2D, 2D array or cube, with the swizzle the texture is sampled with.
    vk::ImageView imageView {};
    vk::Format format;
    vk::ImageAspectFlags aspect;
    uint32_t width;
    uint32_t height;

    uint8_t getLevels() const { return m_levels; }
    auto getUsage() const { return m_usage; }

private:
    vk::Device m_device {};
    std::vector<vk::ImageLayout> m_rangeLayouts;
    std::vector<vk::ImageView> m_layerViews;
    uint8_t m_levels = 1;
    uint8_t m_layerCount = 1;
    TextureType m_type = TextureType::Texture2D;
    vk::SampleCountFlagBits m_samples = vk::SampleCountFlagBits::e1;
    vk::ImageUsageFlags m_usage;
    vk::ComponentMapping m_components;
    bool m_ownsImage = false;

    void createViews();
    vk::ImageView createImageView(vk::ImageViewType viewType, uint32_t baseLayer, uint32_t layerCount,
                                  vk::ComponentMapping components = {}) const;
    std::optional<uint32_t> findMemoryType(vk::PhysicalDevice physicalDevice, uint32_t typeFilter, vk::MemoryPropertyFlags properties);
};

}
