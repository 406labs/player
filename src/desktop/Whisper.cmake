# Keep the inference engine and its build settings out of the playback process.
include(FetchContent)
# On x86-64 Windows and Linux, ggml builds one CPU library per level of processor instructions
# and each helper loads the fastest one the processor runs. Macs use Metal, and ARM's baseline
# already has the instructions that matter.
if(NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(player_ggml_variants_default ON)
else()
    set(player_ggml_variants_default OFF)
endif()
option(PLAYER_GGML_VARIANTS "Build ggml's CPU variants and load the best at run time" ${player_ggml_variants_default})
# The Vulkan backend is one more loadable library, so it needs the variants' build. A computer
# without a Vulkan driver or GPU skips it and keeps the CPU.
option(PLAYER_GGML_VULKAN "Build ggml's Vulkan backend and use the GPU when one can run it" ${PLAYER_GGML_VARIANTS})
if(PLAYER_GGML_VULKAN AND NOT PLAYER_GGML_VARIANTS)
    message(FATAL_ERROR "PLAYER_GGML_VULKAN needs PLAYER_GGML_VARIANTS")
endif()
# Packaging scripts read this to know whether the helpers need their CPU folders.
if(PLAYER_GGML_VARIANTS)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ggml-variants.txt" "ON\n")
else()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ggml-variants.txt" "OFF\n")
endif()
# With OpenMP, the engines' threads can sleep while they wait for each other. Without it they never
# do, and a job almost stops while another program is busy. ggml would only warn and build without
# it, so this stops the build. On Macs the GPU does the work, and Apple's compiler has no OpenMP.
if(NOT APPLE)
    find_package(OpenMP REQUIRED COMPONENTS C CXX)
endif()
function(player_whisper)
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(WHISPER_BUILD_IS_DEV OFF)
    set(WHISPER_ALL_WARNINGS OFF)
    set(GGML_NATIVE OFF)
    if(APPLE)
        set(GGML_OPENMP OFF)
    else()
        set(GGML_OPENMP ON)
    endif()
    set(GGML_CCACHE OFF)
    if(PLAYER_GGML_VARIANTS)
        # The variants are loadable libraries, which need ggml itself to be shared too.
        # The base libraries sit next to the helper, the variants in their own folder.
        set(BUILD_SHARED_LIBS ON)
        set(GGML_BACKEND_DL ON)
        set(GGML_CPU_ALL_VARIANTS ON)
        # Found next to each other wherever they are installed.
        set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
        set(CMAKE_INSTALL_RPATH "$ORIGIN:$ORIGIN/..")
        set(GGML_VULKAN ${PLAYER_GGML_VULKAN})
    else()
        # ggml enables these independently of GGML_NATIVE on x86.
        foreach(instruction SSE42 AVX AVX2 BMI2 FMA F16C)
            set(GGML_${instruction} OFF)
        endforeach()
    endif()
    if(APPLE)
        set(GGML_METAL ON)
        set(GGML_METAL_EMBED_LIBRARY ON)
    endif()
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(whispercpp
        URL https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/96ec4d9823e9d0211944172da35f9f29134af990
        URL_HASH SHA256=4d46e659151f31535b3947e322a58b0c604d3cbe93dfb284294e989a19d25ad7)
    FetchContent_MakeAvailable(whispercpp)
    set_property(DIRECTORY "${whispercpp_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL YES)
    if(PLAYER_GGML_VARIANTS)
        # The translation engine ships its own ggml, so the names say whose they are. Unversioned
        # names keep each library a single file to package.
        set_target_properties(ggml PROPERTIES OUTPUT_NAME whisper-ggml)
        set_target_properties(ggml-base PROPERTIES OUTPUT_NAME whisper-ggml-base)
        foreach(library whisper ggml ggml-base)
            set_target_properties(${library} PROPERTIES
                LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>"
                RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}>")
            set_property(TARGET ${library} PROPERTY VERSION)
            set_property(TARGET ${library} PROPERTY SOVERSION)
        endforeach()
        get_property(ggml_targets DIRECTORY "${whispercpp_SOURCE_DIR}/ggml/src" PROPERTY BUILDSYSTEM_TARGETS)
        list(FILTER ggml_targets INCLUDE REGEX "^ggml-cpu-")
        if(NOT ggml_targets)
            message(FATAL_ERROR "whisper.cpp built no CPU variants")
        endif()
        set_target_properties(${ggml_targets} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/whisper-cpu>")
        if(PLAYER_GGML_VULKAN)
            set_target_properties(ggml-vulkan PROPERTIES LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/whisper-gpu>")
            list(APPEND ggml_targets ggml-vulkan)
        endif()
        # ggml looks for ggml-cpu-*.dll on Windows, without the lib MinGW adds.
        if(WIN32)
            set_target_properties(${ggml_targets} PROPERTIES PREFIX "")
        endif()
    endif()
    # Bundle the engine notice and credit the separately downloaded models
    # under the same MIT terms. No weights belong in an installation.
    file(READ "${whispercpp_SOURCE_DIR}/LICENSE" whisper_license)
    # Linux packages use the system's OpenMP library, or bring its own notice along.
    set(openmp_license "")
    if(WIN32)
        file(READ openmp-LICENSE.txt openmp_license)
        string(PREPEND openmp_license "\n")
    endif()
    file(CONFIGURE OUTPUT whisper-LICENSE.txt CONTENT [=[whisper.cpp and ggml — https://github.com/ggml-org/whisper.cpp
Optional Whisper weights — https://github.com/openai/whisper/blob/main/LICENSE
Copyright (c) 2022 OpenAI
Optional Silero VAD weights — https://github.com/snakers4/silero-vad/blob/master/LICENSE
Copyright (c) 2020-present Silero Team

@whisper_license@@openmp_license@]=] @ONLY)
endfunction()
player_whisper()

add_executable(player-whisper WhisperHelper.cpp WhisperProtocol.h)
target_link_libraries(player-whisper PRIVATE transcription-cues whisper)
if(PLAYER_GGML_VARIANTS)
    target_compile_definitions(player-whisper PRIVATE PLAYER_GGML_VARIANTS $<$<BOOL:${PLAYER_GGML_VULKAN}>:PLAYER_GGML_VULKAN>)
    # The build keeps its own paths, Qt's included. Installing points it at the package's engines.
    set_target_properties(player-whisper PROPERTIES INSTALL_RPATH "$ORIGIN/../lib/player/engines")
endif()
if(BUILD_TESTING)
    add_executable(whisper-helper-tests WhisperHelperTests.cpp)
    target_link_libraries(whisper-helper-tests PRIVATE Qt6::Core)
    if(PLAYER_GGML_VARIANTS)
        target_compile_definitions(whisper-helper-tests PRIVATE PLAYER_GGML_VARIANTS $<$<BOOL:${PLAYER_GGML_VULKAN}>:PLAYER_GGML_VULKAN>)
    endif()
    add_dependencies(whisper-helper-tests player-whisper)
    add_test(NAME whisper-helper COMMAND whisper-helper-tests $<TARGET_FILE:player-whisper>)
endif()
