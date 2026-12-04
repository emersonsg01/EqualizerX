# The same DSP as the desktop (core/ and effects/), compiled for Android.
cmake_minimum_required(VERSION 3.22)
project(eqx_android CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(EQX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)

add_library(eqx_android SHARED
    eqx_jni.cpp
    mobile_chain.cpp
    ${EQX_ROOT}/core/src/biquad.cpp
    ${EQX_ROOT}/core/src/processor.cpp
    ${EQX_ROOT}/core/src/channel_mapper.cpp
    ${EQX_ROOT}/effects/src/equalizer.cpp
    ${EQX_ROOT}/effects/src/bass_boost.cpp
    ${EQX_ROOT}/effects/src/bass_enhancer.cpp
    ${EQX_ROOT}/effects/src/treble_enhancer.cpp
    ${EQX_ROOT}/effects/src/loudness.cpp
    ${EQX_ROOT}/effects/src/surround.cpp
    ${EQX_ROOT}/effects/src/spatial.cpp
    ${EQX_ROOT}/effects/src/dynamics.cpp
    ${EQX_ROOT}/effects/src/gain_stage.cpp)

target_include_directories(eqx_android PRIVATE
    ${EQX_ROOT}/core/include
    ${EQX_ROOT}/effects/include
    ${EQX_ROOT}/effects/src)
target_compile_options(eqx_android PRIVATE -O3 -ffast-math -fno-finite-math-only -Wall)
target_link_libraries(eqx_android PRIVATE android log)
