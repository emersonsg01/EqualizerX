# eqx_bench: DSP cost per effect and long-run (soak) test of the engine.
# Not part of the product: build it explicitly (cmake --build ... --target eqx_bench).
add_executable(eqx_bench EXCLUDE_FROM_ALL main.cpp)
target_link_libraries(eqx_bench PRIVATE eqx_audio)
if(WIN32)
    target_link_libraries(eqx_bench PRIVATE psapi)
endif()
eqx_configure_target(eqx_bench)
