add_executable(eqxctl
    main.cpp
    service_launcher.cpp
    service_launcher.hpp)
target_link_libraries(eqxctl PRIVATE eqx::ipc eqx::common)
eqx_configure_target(eqxctl)
