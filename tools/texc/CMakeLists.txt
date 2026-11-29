cmake_minimum_required(VERSION 3.22)
project(texc)

set(CMAKE_CXX_STANDARD 23)

# always build optimized, even in Debug configs
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_RELEASE}")

# The packer and stb_image are compiled into texc instead of linking ailo_texture and stb_image, which are built with
# the engine's flags: decoding is where texc spends its time, and the flags above only apply to targets made here.
add_executable(texc
        src/main.cpp
        src/TextureDefinition.cpp
        src/TextureDefinition.h
        src/TextureEncoder.cpp
        src/TextureEncoder.h
        src/TextureFormats.cpp
        src/TextureFormats.h
        ${CMAKE_SOURCE_DIR}/ailo/render/texture/TexturePackage.cpp
        ${CMAKE_SOURCE_DIR}/ailo/render/texture/TexturePacker.cpp
        ${CMAKE_SOURCE_DIR}/third_party/stb_image/src/stb_image.cpp
)

# Added here rather than at the top level so it gets the optimized flags above; only texc links it.
set(BASISU_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/basis_universal ${CMAKE_CURRENT_BINARY_DIR}/basis_universal EXCLUDE_FROM_ALL)
# basisu passes BASISU_SUPPORT_SSE through its directory's CMAKE_CXX_FLAGS, and its headers depend on it.
if (BASISU_SSE)
    target_compile_definitions(basisu_encoder INTERFACE BASISU_SUPPORT_SSE=1)
else()
    target_compile_definitions(basisu_encoder INTERFACE BASISU_SUPPORT_SSE=0)
endif()

# ASTC encoder (Arm astc-encoder), for the android target. Its library is built for a single SIMD backend picked from
# the host CPU, as texc only runs on the build machine. ASTCENC_CLI would switch the library to the static MSVC runtime.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" TEXC_HOST_CPU)
if(TEXC_HOST_CPU MATCHES "^(arm64|aarch64)$")
    set(TEXC_ASTCENC_ISA neon)
    set(ASTCENC_ISA_NEON ON CACHE BOOL "" FORCE)
elseif(TEXC_HOST_CPU MATCHES "^(amd64|x86_64)$")
    set(TEXC_ASTCENC_ISA avx2)
    set(ASTCENC_ISA_AVX2 ON CACHE BOOL "" FORCE)
else()
    set(TEXC_ASTCENC_ISA none)
    set(ASTCENC_ISA_NONE ON CACHE BOOL "" FORCE)
endif()
set(ASTCENC_CLI OFF CACHE BOOL "" FORCE)
set(ASTCENC_WERROR OFF CACHE BOOL "" FORCE)
set(ASTCENC_UNIVERSAL_BUILD OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/astc-encoder ${CMAKE_CURRENT_BINARY_DIR}/astc-encoder EXCLUDE_FROM_ALL)

target_include_directories(texc PRIVATE
        ${CMAKE_SOURCE_DIR}/ailo
        ${CMAKE_SOURCE_DIR}/third_party/stb_image/include
        ${CMAKE_SOURCE_DIR}/third_party/basis_universal
)

target_link_libraries(texc PRIVATE
        ailo_fileio
        ailo_json
        basisu_encoder
        astcenc-${TEXC_ASTCENC_ISA}-static
)
