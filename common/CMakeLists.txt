configure_file(
    include/eqx/common/version.hpp.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/eqx/common/version.hpp"
    @ONLY)

add_library(eqx_common STATIC
    src/log.cpp
    include/eqx/common/log.hpp)
add_library(eqx::common ALIAS eqx_common)

target_include_directories(eqx_common PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(eqx_common PUBLIC cxx_std_20)
target_link_libraries(eqx_common PUBLIC Threads::Threads)
eqx_configure_target(eqx_common)
