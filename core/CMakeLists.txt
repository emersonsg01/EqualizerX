# Audio core building blocks shared by every DSP module.
add_library(eqx_dsp STATIC
    include/eqx/dsp/audio_block.hpp
    include/eqx/dsp/biquad.hpp
    include/eqx/dsp/channel_mapper.hpp
    include/eqx/dsp/math.hpp
    include/eqx/dsp/resampler.hpp
    include/eqx/dsp/parameter.hpp
    include/eqx/dsp/processor.hpp
    include/eqx/dsp/smoothed_value.hpp
    include/eqx/dsp/spectrum.hpp
    src/biquad.cpp
    src/channel_mapper.cpp
    src/processor.cpp
    src/resampler.cpp
    src/spectrum.cpp)
add_library(eqx::dsp ALIAS eqx_dsp)

target_include_directories(eqx_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(eqx_dsp PUBLIC cxx_std_20)
eqx_configure_target(eqx_dsp)

# JSON for settings/profile persistence (header-only).
find_package(nlohmann_json 3.11 QUIET)
if(NOT nlohmann_json_FOUND)
    include(FetchContent)
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(nlohmann_json)
endif()

# Audio engine: per-device chains, metering, routing of sources to outputs.
add_library(eqx_audio STATIC
    include/eqx/audio/audio_engine.hpp
    include/eqx/audio/device_chain.hpp
    include/eqx/audio/latency_probe.hpp
    include/eqx/audio/level_meter.hpp
    include/eqx/audio/settings_store.hpp
    include/eqx/audio/spsc_ring_buffer.hpp
    include/eqx/media/decoder.hpp
    include/eqx/media/player.hpp
    src/audio_engine.cpp
    src/decoder.cpp
    src/player.cpp
    src/device_chain.cpp
    src/latency_probe.cpp
    src/settings_store.cpp)
add_library(eqx::audio ALIAS eqx_audio)

target_include_directories(eqx_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(eqx_audio PUBLIC eqx_dsp eqx_effects eqx_plugins eqx_backends eqx_common
                                PRIVATE nlohmann_json::nlohmann_json)
eqx_configure_target(eqx_audio)

if(WIN32)
    # Media Foundation (player decoding) and the shell property system (tags).
    target_link_libraries(eqx_audio PRIVATE mfplat mfreadwrite mfuuid propsys shlwapi ole32 avrt winmm)
endif()
