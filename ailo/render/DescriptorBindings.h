#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "render/vulkan/Resources.h"

namespace ailo {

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

}
