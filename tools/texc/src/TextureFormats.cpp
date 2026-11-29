#include "TextureFormats.h"

#include <span>
#include <stdexcept>
#include <string>

using ailo::TextureFormat;

namespace texc {

namespace {

enum class Alpha : uint8_t {
    Any,
    Opaque,     // only matches textures without alpha
};

struct FormatRule {
    Usage usage;
    std::optional<Quality> quality;     // nullopt: any quality
    Alpha alpha;
    TextureFormat format;
};

// The first rule that matches wins. Opaque color drops to BC1 (half the size of BC3/BC7) unless the quality is high.
constexpr FormatRule kDesktopFormats[] = {
    { Usage::Color,  Quality::Low,    Alpha::Opaque, TextureFormat::BC1 },
    { Usage::Color,  Quality::Low,    Alpha::Any,    TextureFormat::BC3 },
    { Usage::Color,  Quality::Normal, Alpha::Opaque, TextureFormat::BC1 },
    { Usage::Color,  Quality::Normal, Alpha::Any,    TextureFormat::BC3 },
    { Usage::Color,  Quality::High,   Alpha::Any,    TextureFormat::BC7 },
    { Usage::Normal, std::nullopt,    Alpha::Any,    TextureFormat::BC5 },
    { Usage::Hdr,    std::nullopt,    Alpha::Any,    TextureFormat::BC6H },
};

// Mobile GPUs have ASTC instead of BC. Its bit rate does not depend on alpha, so the quality picks the block size alone.
// HDR stays uncompressed: ASTC HDR is missing on Adreno.
constexpr FormatRule kAndroidFormats[] = {
    { Usage::Color,  Quality::Low,    Alpha::Any, TextureFormat::ASTC_8x8 },
    { Usage::Color,  Quality::Normal, Alpha::Any, TextureFormat::ASTC_6x6 },
    { Usage::Color,  Quality::High,   Alpha::Any, TextureFormat::ASTC_4x4 },
    { Usage::Normal, Quality::High,   Alpha::Any, TextureFormat::ASTC_4x4 },
    { Usage::Normal, std::nullopt,    Alpha::Any, TextureFormat::ASTC_6x6 },
    { Usage::Hdr,    std::nullopt,    Alpha::Any, TextureFormat::RG11B10F },
};

std::span<const FormatRule> formatTable(Target target) {
    switch (target) {
        case Target::Desktop: return kDesktopFormats;
        case Target::Android: return kAndroidFormats;
    }
    throw std::logic_error("unknown target");
}

}

std::string_view toString(Usage usage) {
    switch (usage) {
        case Usage::Color:  return "color";
        case Usage::Normal: return "normal";
        case Usage::Hdr:    return "hdr";
    }
    return "?";
}

std::string_view toString(Quality quality) {
    switch (quality) {
        case Quality::Low:    return "low";
        case Quality::Normal: return "normal";
        case Quality::High:   return "high";
    }
    return "?";
}

std::string_view toString(Target target) {
    switch (target) {
        case Target::Desktop: return "desktop";
        case Target::Android: return "android";
    }
    return "?";
}

std::optional<Usage> parseUsage(std::string_view name) {
    for (auto usage : { Usage::Color, Usage::Normal, Usage::Hdr }) {
        if (name == toString(usage)) return usage;
    }
    return std::nullopt;
}

std::optional<Quality> parseQuality(std::string_view name) {
    for (auto quality : { Quality::Low, Quality::Normal, Quality::High }) {
        if (name == toString(quality)) return quality;
    }
    return std::nullopt;
}

std::optional<Target> parseTarget(std::string_view name) {
    for (auto target : { Target::Desktop, Target::Android }) {
        if (name == toString(target)) return target;
    }
    return std::nullopt;
}

std::optional<TextureFormat> parseFormat(std::string_view name) {
    for (auto format : { TextureFormat::RGBA8, TextureFormat::RGBA16F, TextureFormat::RGBA32F, TextureFormat::RG11B10F,
                         TextureFormat::BC1, TextureFormat::BC3, TextureFormat::BC4, TextureFormat::BC5,
                         TextureFormat::BC6H, TextureFormat::BC7, TextureFormat::ASTC_4x4, TextureFormat::ASTC_6x6,
                         TextureFormat::ASTC_8x8 }) {
        if (name == ailo::toString(format)) return format;
    }
    return std::nullopt;
}

std::optional<TextureFormat> withSrgb(TextureFormat format) {
    switch (format) {
        case TextureFormat::RGBA8: return TextureFormat::RGBA8_SRGB;
        case TextureFormat::BC1:   return TextureFormat::BC1_SRGB;
        case TextureFormat::BC3:   return TextureFormat::BC3_SRGB;
        case TextureFormat::BC7:   return TextureFormat::BC7_SRGB;
        case TextureFormat::ASTC_4x4: return TextureFormat::ASTC_4x4_SRGB;
        case TextureFormat::ASTC_6x6: return TextureFormat::ASTC_6x6_SRGB;
        case TextureFormat::ASTC_8x8: return TextureFormat::ASTC_8x8_SRGB;
        default:                   return ailo::isSrgb(format) ? std::optional(format) : std::nullopt;
    }
}

TextureFormat chooseFormat(Target target, Usage usage, Quality quality, bool alpha) {
    for (const auto& rule : formatTable(target)) {
        if (rule.usage != usage) continue;
        if (rule.quality && *rule.quality != quality) continue;
        if (rule.alpha == Alpha::Opaque && alpha) continue;
        return rule.format;
    }
    throw std::logic_error("the " + std::string(toString(target)) + " format table has no rule for " +
                           std::string(toString(usage)) + " textures of " + std::string(toString(quality)) + " quality");
}

bool supports(Target target, TextureFormat format) {
    switch (target) {
        // Discrete desktop GPUs have no ASTC.
        case Target::Desktop: return !isAstc(format);
        // Linear filtering of 32-bit floats is optional in Vulkan and rare on mobile GPUs.
        case Target::Android: return (isAstc(format) || !ailo::isCompressed(format)) && format != TextureFormat::RGBA32F;
    }
    return false;
}

bool isHdrFormat(TextureFormat format) {
    return format == TextureFormat::BC6H || format == TextureFormat::RG11B10F || format == TextureFormat::RGBA16F ||
           format == TextureFormat::RGBA32F;
}

bool isAstc(TextureFormat format) {
    switch (format) {
        case TextureFormat::ASTC_4x4:
        case TextureFormat::ASTC_4x4_SRGB:
        case TextureFormat::ASTC_6x6:
        case TextureFormat::ASTC_6x6_SRGB:
        case TextureFormat::ASTC_8x8:
        case TextureFormat::ASTC_8x8_SRGB: return true;
        default:                           return false;
    }
}

}
