#pragma once

#include <cstdint>
#include <limits>
#include <variant>
#include <vector>

#include "render/RenderApiEnums.h"
#include "render/vulkan/Resources.h"

namespace ailo {

class RenderAPI;

// Owns a descriptor set and remembers what each binding points at, so setting a binding to what it already holds
// costs nothing. Rewriting a set that's in flight makes the backend allocate a copy, so callers can set every
// binding every frame and only pay when something actually changed.
class DescriptorSet {
public:
    static constexpr uint64_t kWholeSize = std::numeric_limits<uint64_t>::max();

    DescriptorSet() = default;
    DescriptorSet(RenderAPI& api, DescriptorSetLayoutHandle layout);

    void setBuffer(RenderAPI& api, uint32_t binding, BufferHandle buffer, uint64_t offset = 0, uint64_t size = kWholeSize);
    void setTexture(RenderAPI& api, uint32_t binding, TextureHandle texture, const SamplerParams& sampler = {});

    DescriptorSetHandle getHandle() const { return m_set.getHandle(); }
    operator DescriptorSetHandle() const { return m_set.getHandle(); }
    explicit operator bool() const { return static_cast<bool>(m_set); }

private:
    struct BufferBinding {
        BufferHandle buffer;
        uint64_t offset;
        uint64_t size;

        bool operator==(const BufferBinding&) const = default;
    };

    struct TextureBinding {
        TextureHandle texture;
        SamplerParams sampler;

        bool operator==(const TextureBinding&) const = default;
    };

    using Binding = std::variant<std::monostate, BufferBinding, TextureBinding>;

    // Returns the binding's slot, growing the cache to fit.
    Binding& slot(uint32_t binding);

    Unique<gpu::DescriptorSet> m_set;
    std::vector<Binding> m_bindings;
};

}
