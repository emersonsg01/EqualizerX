add_executable(eqxctl main.cpp)
target_link_libraries(eqxctl PRIVATE eqx::ipc eqx::common)
eqx_configure_target(eqxctl)
