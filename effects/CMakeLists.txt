add_library(eqx_effects STATIC
    include/eqx/effects/bass_boost.hpp
    include/eqx/effects/bass_enhancer.hpp
    include/eqx/effects/crossover.hpp
    include/eqx/effects/dynamics.hpp
    src/dynamics.cpp
    include/eqx/effects/equalizer.hpp
    include/eqx/effects/gain_stage.hpp
    include/eqx/effects/loudness.hpp
    include/eqx/effects/channel_gains.hpp
    src/channel_gains.cpp
    include/eqx/effects/spatial.hpp
    src/spatial.cpp
    include/eqx/effects/surround.hpp
    include/eqx/effects/sync_delay.hpp
    src/sync_delay.cpp
    include/eqx/effects/treble_enhancer.hpp
    src/bass_boost.cpp
    src/bass_enhancer.cpp
    src/crossover.cpp
    src/equalizer.cpp
    src/gain_stage.cpp
    src/harmonics.hpp
    src/loudness.cpp
    src/surround.cpp
    src/treble_enhancer.cpp)
add_library(eqx::effects ALIAS eqx_effects)

target_include_directories(eqx_effects PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(eqx_effects PUBLIC eqx::dsp)
eqx_configure_target(eqx_effects)
