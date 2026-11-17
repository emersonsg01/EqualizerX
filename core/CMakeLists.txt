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
