#include "Tracing.h"

#include <cstring>
#include <string_view>
#include <vector>

#include <tracy/TracyC.h>

namespace ailo::tracing {

namespace {

// Scopes always nest within a thread, so the last zone begun is the first to end.
thread_local std::vector<TracyCZoneCtx> t_zones;

bool isRecording() {
#if defined(TRACY_ON_DEMAND)
    return ___tracy_connected() != 0;
#else
    return true;
#endif
}

// Tracy has no categories: zones of the same category share a color instead (0xRRGGBB, from the string's FNV-1a hash).
uint32_t categoryColor(std::string_view category) {
    uint32_t hash = 2166136261u;
    for (char c : category) {
        hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    }
    // Keeps every channel in the middle of its range, readable under the zone's name. Tracy takes 0 as "no color".
    return (hash & 0x7F7F7Fu) + 0x404040u;
}

}

void initialize() {
    ___tracy_set_thread_name("Main");
}

void beginSlice(const char* category, const char* name, const char* file, uint32_t line) {
    // An inactive zone is still pushed, so the stack stays balanced if a viewer connects before the scope ends.
    TracyCZoneCtx zone {};
    if (isRecording()) {
        const size_t categoryLength = std::strlen(category);
        const uint64_t location = ___tracy_alloc_srcloc(
            line, file, std::strlen(file), name, std::strlen(name), categoryColor({ category, categoryLength }));
        // Takes ownership of the location, also when the viewer has disconnected in the meantime.
        zone = ___tracy_emit_zone_begin_alloc(location, 1);
        ___tracy_emit_zone_text(zone, category, categoryLength);
    }
    t_zones.push_back(zone);
}

void endSlice(const char*) {
    ___tracy_emit_zone_end(t_zones.back());
    t_zones.pop_back();
}

void markFrame() {
    ___tracy_emit_frame_mark(nullptr);
}

}
