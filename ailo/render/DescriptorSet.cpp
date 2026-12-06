#include "DescriptorSet.h"

#include <cassert>

#include "RenderAPI.h"

namespace ailo {

DescriptorSet::DescriptorSet(RenderAPI& api, DescriptorSetLayoutHandle layout)
    : m_set(api.createDescriptorSet(layout)) {}

void DescriptorSet::setBuffer(RenderAPI& api, uint32_t binding, BufferHandle buffer, uint64_t offset, uint64_t size) {
    assert(m_set);
    const BufferBinding value { buffer, offset, size };
    Binding& current = slot(binding);
    if (const auto* bound = std::get_if<BufferBinding>(&current); bound && *bound == value) {
        return;
    }
    api.updateDescriptorSetBuffer(m_set, buffer, binding, offset, size);
    current = value;
}

void DescriptorSet::setTexture(RenderAPI& api, uint32_t binding, TextureHandle texture, const SamplerParams& sampler) {
    assert(m_set);
    const TextureBinding value { texture, sampler };
    Binding& current = slot(binding);
    if (const auto* bound = std::get_if<TextureBinding>(&current); bound && *bound == value) {
        return;
    }
    api.updateDescriptorSetTexture(m_set, texture, binding, sampler);
    current = value;
}

DescriptorSet::Binding& DescriptorSet::slot(uint32_t binding) {
    if (m_bindings.size() <= binding) {
        m_bindings.resize(binding + 1);
    }
    return m_bindings[binding];
}

}
