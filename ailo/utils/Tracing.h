#pragma once

#include <cstdint>

#define AILO_TRACING_CATEGORY_APP        "ailo/App"
#define AILO_TRACING_CATEGORY_PLATFORM   "ailo/Platform"
#define AILO_TRACING_CATEGORY_ASSETS     "ailo/Assets"
#define AILO_TRACING_CATEGORY_RENDER     "ailo/Render"
#define AILO_TRACING_CATEGORY_GRAPHICS   "ailo/Graphics"
#define AILO_TRACING_CATEGORY_PHYSICS    "ailo/Physics"
#define AILO_TRACING_CATEGORY_ANIMATION  "ailo/Animation"
#define AILO_TRACING_CATEGORY_UI         "ailo/UI"

namespace ailo::tracing {

void initialize();
void beginSlice(const char* category, const char* name, const char* file, uint32_t line);
void endSlice(const char* category);
void markFrame();

class Scope {
public:
    Scope(const char* category, const char* name, const char* file, uint32_t line) : m_category(category) {
        beginSlice(category, name, file, line);
    }
    ~Scope() { endSlice(m_category); }

    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    const char* m_category;
};

}

#define AILO_TRACING_CONCAT_IMPL(a, b) a##b
#define AILO_TRACING_CONCAT(a, b) AILO_TRACING_CONCAT_IMPL(a, b)

// AILO_TRACING(category) records the enclosing scope under the function's name. AILO_TRACING_FRAME() marks the end of a
// frame.
#if defined(AILO_TRACING_ENABLED)
#define AILO_TRACING(category) \
    const ::ailo::tracing::Scope AILO_TRACING_CONCAT(ailoTracingScope, __LINE__)(category, __FUNCTION__, __FILE__, __LINE__)
#define AILO_TRACING_FRAME() ::ailo::tracing::markFrame()
#else
// Still names the category, so that a misspelled category macro fails to compile in every build.
#define AILO_TRACING(category) static_cast<void>(category)
#define AILO_TRACING_FRAME() static_cast<void>(0)
#endif
