#pragma once

#include <vulkan/vulkan_core.h>
#include "render/RenderAPI.h"

namespace ailo::vkutils {

vk::CullModeFlags getCullMode(CullingMode mode);
vk::BlendOp getBlendOp(BlendOperation);
vk::BlendFactor getBlendFunction(BlendFunction);
vk::CompareOp getCompareOperation(CompareOp);
vk::Filter getFilter(SamplerFilter);
vk::SamplerMipmapMode getMipmapMode(SamplerMipmapMode);
vk::SamplerAddressMode getWrapMode(SamplerWrapMode);
vk::BufferUsageFlagBits getBufferUsage(BufferBinding);
vk::IndexType getIndexType(IndexType);
vk::ImageUsageFlags getTextureUsage(TextureUsage);
vk::Format getFormat(TextureFormat);
vk::ComponentMapping getComponentMapping(TextureSwizzle);
vk::SampleCountFlagBits getSampleCount(uint8_t samples);

std::tuple<vk::AccessFlags, vk::PipelineStageFlags> getTransitionSrcAccess(vk::ImageLayout);
std::tuple<vk::AccessFlags, vk::PipelineStageFlags> getTransitionDstAccess(vk::ImageLayout);

}
