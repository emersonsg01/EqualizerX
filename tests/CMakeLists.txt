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
    test_engine.cpp)
target_link_libraries(eqx_tests PRIVATE
    eqx_service_core eqx::effects eqx::dsp eqx::ipc eqx::common GTest::gtest_main)
eqx_configure_target(eqx_tests)

include(GoogleTest)
gtest_discover_tests(eqx_tests DISCOVERY_TIMEOUT 30 PROPERTIES TIMEOUT 30)
