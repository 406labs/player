include(ExternalProject)
if(POLICY CMP0225)
    cmake_policy(SET CMP0225 NEW)
endif()

# Build in a separate CMake graph so llama.cpp and whisper.cpp each use
# their own pinned ggml. No model files are downloaded at build time.
set(translation_helper "${CMAKE_CURRENT_BINARY_DIR}/player-translate${CMAKE_EXECUTABLE_SUFFIX}")
set(FETCHCONTENT_SOURCE_DIR_LLAMACPP "" CACHE PATH "Use an existing llama.cpp v1.2.0 source directory")
# Preserve list-valued options as single arguments across the nested configure.
# AppImage builds pass a Qt prefix and a separate media dependency prefix.
list(JOIN CMAKE_PREFIX_PATH "|" translation_prefixes)
list(JOIN CMAKE_OSX_ARCHITECTURES "|" translation_archs)
ExternalProject_Add(translation-runtime
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/translation"
    BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/translation"
    LIST_SEPARATOR "|"
    CMAKE_ARGS
        "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
        "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
        "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
        "-DCMAKE_OSX_ARCHITECTURES=${translation_archs}"
        "-DQt6_DIR=${Qt6_DIR}"
        "-DCMAKE_PREFIX_PATH=${translation_prefixes}"
        "-DPLAYER_OUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}"
        "-DFETCHCONTENT_SOURCE_DIR_LLAMACPP=${FETCHCONTENT_SOURCE_DIR_LLAMACPP}"
        "-DPLAYER_GGML_VARIANTS=${PLAYER_GGML_VARIANTS}"
        "-DPLAYER_GGML_VULKAN=${PLAYER_GGML_VULKAN}"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config "$<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,Release>" --target player-translate --parallel 3
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS "${translation_helper}"
    INSTALL_COMMAND ""
    STEP_TARGETS configure)

# With the GPU code, the engine also carries a shader compiler, whose notices come along.
if(PLAYER_GGML_VULKAN)
    file(READ translation/LICENSE.txt translate_license)
    file(READ translation/gpu-LICENSE.txt translate_gpu_license)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/translate-LICENSE.in" "${translate_license}\n${translate_gpu_license}")
    configure_file("${CMAKE_CURRENT_BINARY_DIR}/translate-LICENSE.in" translate-LICENSE.txt COPYONLY)
else()
    configure_file(translation/LICENSE.txt translate-LICENSE.txt COPYONLY)
endif()
set(translation_notice "${CMAKE_CURRENT_BINARY_DIR}/translate-LICENSE.txt")
