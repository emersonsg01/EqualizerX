# Audio core building blocks shared by every DSP module.
add_library(eqx_dsp STATIC
    include/eqx/dsp/audio_block.hpp
    include/eqx/dsp/biquad.hpp
    include/eqx/dsp/math.hpp
    include/eqx/dsp/parameter.hpp
    include/eqx/dsp/processor.hpp
    include/eqx/dsp/smoothed_value.hpp
    src/biquad.cpp
    src/processor.cpp)
add_library(eqx::dsp ALIAS eqx_dsp)

target_include_directories(eqx_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(eqx_dsp PUBLIC cxx_std_20)
eqx_configure_target(eqx_dsp)

# Audio engine: per-device chains, metering, routing of sources to outputs.
add_library(eqx_audio STATIC
    include/eqx/audio/audio_engine.hpp
    include/eqx/audio/device_chain.hpp
    include/eqx/audio/level_meter.hpp
    include/eqx/audio/spsc_ring_buffer.hpp
    src/audio_engine.cpp
    src/device_chain.cpp)
add_library(eqx::audio ALIAS eqx_audio)

target_include_directories(eqx_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(eqx_audio PUBLIC eqx_dsp eqx_effects eqx_backends eqx_common)
eqx_configure_target(eqx_audio)
