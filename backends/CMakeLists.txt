add_library(eqx_backends STATIC
    include/eqx/backends/audio_backend.hpp
    src/backend_factory.cpp
    src/null_backend.cpp)
add_library(eqx::backends ALIAS eqx_backends)

if(WIN32)
    target_sources(eqx_backends PRIVATE src/wasapi_backend.cpp)
    target_link_libraries(eqx_backends PRIVATE ole32 avrt winmm mmdevapi)
endif()

target_include_directories(eqx_backends PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(eqx_backends PUBLIC eqx::dsp eqx::common)
eqx_configure_target(eqx_backends)
