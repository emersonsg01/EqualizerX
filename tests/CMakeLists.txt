find_package(GTest 1.14 QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(eqx_tests
    signal_utils.hpp
    test_helpers.hpp
    test_line_buffer.cpp
    test_ipc.cpp
    test_service.cpp
    test_dsp.cpp
    test_effects.cpp
    test_crossover.cpp
    test_engine.cpp
    test_resampler.cpp
    test_latency_probe.cpp
    test_settings.cpp
    test_dynamics.cpp
    test_spatial.cpp
    test_spectrum.cpp
    test_player.cpp
    test_remote.cpp)
target_link_libraries(eqx_tests PRIVATE
    eqx_service_core eqx::effects eqx::dsp eqx::ipc eqx::common GTest::gtest_main)
eqx_configure_target(eqx_tests)

# VST3 hosting tests: need the plug-in host and a test plug-in module.
if(TARGET EqualizerXPluginHost)
    eqx_add_vst3_module(eqx_test_plugin plugins/test_plugin.cpp)
    target_sources(eqx_tests PRIVATE test_plugins.cpp)
    target_compile_definitions(eqx_tests PRIVATE EQX_TEST_PLUGIN_PATH="$<TARGET_FILE:eqx_test_plugin>")
    add_dependencies(eqx_tests EqualizerXPluginHost eqx_test_plugin)
endif()

include(GoogleTest)
gtest_discover_tests(eqx_tests DISCOVERY_TIMEOUT 30 PROPERTIES TIMEOUT 30)
