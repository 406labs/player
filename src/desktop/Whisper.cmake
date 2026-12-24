# Keep the inference engine and its build settings out of the playback process.
include(FetchContent)
function(player_whisper)
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(WHISPER_BUILD_IS_DEV OFF)
    set(WHISPER_ALL_WARNINGS OFF)
    set(GGML_NATIVE OFF)
    set(GGML_OPENMP OFF)
    set(GGML_CCACHE OFF)
    # ggml enables these independently of GGML_NATIVE on x86.
    foreach(instruction SSE42 AVX AVX2 BMI2 FMA F16C)
        set(GGML_${instruction} OFF)
    endforeach()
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
    # Bundle the engine notice and credit the separately downloaded models
    # under the same MIT terms. No weights belong in an installation.
    file(READ "${whispercpp_SOURCE_DIR}/LICENSE" whisper_license)
    file(CONFIGURE OUTPUT whisper-LICENSE.txt CONTENT [=[whisper.cpp and ggml — https://github.com/ggml-org/whisper.cpp
Optional Whisper weights — https://github.com/openai/whisper/blob/main/LICENSE
Copyright (c) 2022 OpenAI
Optional Silero VAD weights — https://github.com/snakers4/silero-vad/blob/master/LICENSE
Copyright (c) 2020-present Silero Team

@whisper_license@]=] @ONLY)
endfunction()
player_whisper()

add_executable(player-whisper WhisperHelper.cpp WhisperProtocol.h)
target_link_libraries(player-whisper PRIVATE transcription-cues whisper)
if(BUILD_TESTING)
    add_executable(whisper-helper-tests WhisperHelperTests.cpp)
    target_link_libraries(whisper-helper-tests PRIVATE Qt6::Core)
    add_dependencies(whisper-helper-tests player-whisper)
    add_test(NAME whisper-helper COMMAND whisper-helper-tests $<TARGET_FILE:player-whisper>)
endif()
