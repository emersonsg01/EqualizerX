add_executable(eqxctl
    main.cpp
    service_launcher.cpp
    service_launcher.hpp)
target_link_libraries(eqxctl PRIVATE eqx::ipc eqx::common)
eqx_configure_target(eqxctl)
eqx_add_windows_resources(eqxctl "Tesseract Equalizer command-line control")

install(TARGETS eqxctl RUNTIME DESTINATION "${EQX_INSTALL_BINDIR}")
