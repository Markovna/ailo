set(SANDBOX_SOURCES
        main.cpp
        SandboxPlugin.cpp
        SandboxPlugin.h
)
if(ANDROID)
    # Loaded by NativeActivity as libsandbox.so.
    add_library(sandbox SHARED ${SANDBOX_SOURCES})
else()
    add_executable(sandbox ${SANDBOX_SOURCES})
    # Assets are loaded by relative path from the build folder, where sandbox_assets puts them.
    set_target_properties(sandbox PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
endif()
target_link_libraries(sandbox PRIVATE ailo)

# On Android the Gradle project builds the assets into the APK (android/buildSrc).
if(NOT ANDROID)
    add_dependencies(sandbox sandbox_assets)
endif()

add_custom_target(sandbox_assets ALL
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/build/run.py --ninja ${AILO_NINJA}
                --source ${CMAKE_CURRENT_SOURCE_DIR}/assets
                --config ${CMAKE_SOURCE_DIR}/build/config.json
                --tools-dir ${AILO_ASSET_TOOLS_DIR}
                --target ${AILO_ASSET_TARGET}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Building sandbox assets"
        USES_TERMINAL
)
add_dependencies(sandbox_assets ${AILO_ASSET_TOOLS})
