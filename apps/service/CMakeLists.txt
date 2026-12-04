# Service logic as a library so tests can drive it without spawning a process.
add_library(eqx_service_core STATIC
    remote_server.cpp
    remote_server.hpp
    service.cpp
    service.hpp)
target_include_directories(eqx_service_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(eqx_service_core PUBLIC eqx::audio eqx::ipc eqx::common
                                        PRIVATE nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(eqx_service_core PRIVATE ws2_32 iphlpapi)
endif()
eqx_configure_target(eqx_service_core)

add_executable(EqualizerXService main.cpp)
target_link_libraries(EqualizerXService PRIVATE eqx_service_core)
eqx_configure_target(EqualizerXService)
set_target_properties(EqualizerXService PROPERTIES OUTPUT_NAME TesseractEqualizerService)
eqx_add_windows_resources(EqualizerXService "Tesseract Equalizer Audio Service")

install(TARGETS EqualizerXService RUNTIME DESTINATION "${EQX_INSTALL_BINDIR}")
