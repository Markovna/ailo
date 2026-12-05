#pragma once

#include <array>
#include <bit>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include <glm/glm.hpp>

#include "Material.h"
#include "Texture.h"

namespace ailo {

template<typename T>
struct UniformTraits;

template<> struct UniformTraits<float>    { static constexpr auto type = material::ParameterType::Float; };
template<> struct UniformTraits<int32_t>  { static constexpr auto type = material::ParameterType::Int; };
template<> struct UniformTraits<uint32_t> { static constexpr auto type = material::ParameterType::UInt; };
template<> struct UniformTraits<bool>     { static constexpr auto type = material::ParameterType::Bool; };

template<glm::length_t L, typename T, glm::qualifier Q>
struct UniformTraits<glm::vec<L, T, Q>> {
    static constexpr auto type = material::ParameterType(uint8_t(UniformTraits<T>::type) + L - 1);
};

template<glm::qualifier Q> struct UniformTraits<glm::mat<3, 3, float, Q>> { static constexpr auto type = material::ParameterType::Float3x3; };
template<glm::qualifier Q> struct UniformTraits<glm::mat<4, 4, float, Q>> { static constexpr auto type = material::ParameterType::Float4x4; };

template<typename T>
concept UniformValue = requires { UniformTraits<T>::type; };

inline constexpr SamplerParams kMaterialDefaultTextureSampler { .anisotropyLog2 = 4 };

// Parameter values of a Material: owns the MaterialParams uniform buffer and the set 2 descriptor set.
// Sampler parameters start with the built-in texture named by their default.
class MaterialInstance {
public:
    MaterialInstance(RenderAPI*, AssetServer&, AssetPtr<Material>);

    const Material& getMaterial() const { return *m_material; }

    void setParameter(std::string_view name, AssetPtr<Texture> texture, const SamplerParams& sampler = kMaterialDefaultTextureSampler);
    void setParameter(std::string_view name, Shared<gpu::Texture> texture, const SamplerParams& sampler = kMaterialDefaultTextureSampler);

    template<UniformValue T>
    void setParameter(std::string_view name, const T& value) {
        setParameter(name, std::span<const T>(&value, 1));
    }

    // Writes consecutive elements of an array parameter, starting at firstElement.
    template<UniformValue T>
    void setParameter(std::string_view name, std::span<const T> values, uint32_t firstElement = 0) {
        const auto* p = resolveUniform(name, UniformTraits<T>::type, firstElement, uint32_t(values.size()));
        if (!p) return;
        for (uint32_t e = 0; e < values.size(); e++) {
            std::array<uint32_t, kMaxElementWords> words;
            const uint32_t count = toWords(values[e], words.data());
            writeElement(*p, firstElement + e, std::span<const uint32_t>(words.data(), count));
        }
    }

    // words holds componentCount(type) words per element, tightly packed; matrices are column-major.
    void setParameter(std::string_view name, material::ParameterType type, std::span<const uint32_t> words,
                      uint32_t firstElement = 0);

    void setMaskThreshold(float threshold);

    void copyParametersFrom(const MaterialInstance& other);

    // Uploads changed parameters. Call while recording a frame, before drawing with the instance.
    void commit(RenderAPI&);
    void bind(RenderAPI&) const;

    static AssetPtr<MaterialInstance> create(AssetStorage<MaterialInstance>&, AssetServer&, RenderAPI&,
                                             const AssetPtr<Material>&);

private:
    struct Sampler {
        uint32_t binding;
        std::variant<AssetPtr<Texture>, Shared<gpu::Texture>> texture;
        SamplerParams params = kMaterialDefaultTextureSampler;
        bool dirty = true;
    };

    Sampler* findSampler(std::string_view name);
    bool isTextureAssigned(uint32_t binding) const;
    void setTextureAssigned(uint32_t binding, bool assigned);

    static constexpr uint32_t kMaxElementWords = 16;

    // Writes value's components as 32-bit words (matrices column by column) and returns how many.
    template<typename T>
    static uint32_t toWords(const T& value, uint32_t* out) {
        if constexpr (std::is_same_v<T, bool>) {
            *out = value ? 1u : 0u;
            return 1;
        } else if constexpr (std::is_arithmetic_v<T>) {
            *out = std::bit_cast<uint32_t>(value);
            return 1;
        } else {
            uint32_t count = 0;
            for (glm::length_t i = 0; i < T::length(); i++) count += toWords(value[i], out + count);
            return count;
        }
    }

    const material::MaterialParameter* resolveUniform(std::string_view name, material::ParameterType type,
                                                      uint32_t firstElement, uint32_t elementCount) const;
    void writeElement(const material::MaterialParameter& p, uint32_t element, std::span<const uint32_t> words);

    AssetPtr<Material> m_material;
    std::vector<uint8_t> m_uniforms;
    bool m_uniformsDirty = true;
    std::optional<uint32_t> m_samplerMaskOffset;
    Unique<gpu::Buffer> m_uniformBuffer;
    std::vector<Sampler> m_samplers;
    Unique<gpu::DescriptorSet> m_descriptorSet;
};

// Reads a material instance package that matc compiled from a .matinst file. Its material and textures are
// loaded as dependencies.
class MaterialInstanceLoader : public AssetLoader<MaterialInstance> {
public:
    MaterialInstanceLoader(RenderAPI* renderApi, AssetServer* server) : m_renderApi(renderApi), m_server(server) {}

    constexpr std::span<const std::string_view> extensions() const override { return kExtensions; }

protected:
    void load(const std::string& key, std::span<const uint8_t> bytes, LoadContext<MaterialInstance>& ctx) override;

private:
    static constexpr std::array<std::string_view, 1> kExtensions = { ".matinst" };

    RenderAPI* m_renderApi;
    AssetServer* m_server;
};

}
