# EqualizerXPluginHost: one process per plug-in instance (Windows / VST3).
add_executable(EqualizerXPluginHost WIN32
    main.cpp
    editor_window.cpp
    editor_window.hpp
    vst3_instance.cpp
    vst3_instance.hpp)
target_link_libraries(EqualizerXPluginHost PRIVATE
    eqx_vst3_hosting eqx::plugins eqx::ipc eqx::common nlohmann_json::nlohmann_json avrt ole32 shell32)
target_compile_definitions(EqualizerXPluginHost PRIVATE UNICODE _UNICODE)
eqx_configure_target(EqualizerXPluginHost)
set_target_properties(EqualizerXPluginHost PROPERTIES OUTPUT_NAME TesseractEqualizerPluginHost)
eqx_add_windows_resources(EqualizerXPluginHost "Tesseract Equalizer Plugin Host")

install(TARGETS EqualizerXPluginHost RUNTIME DESTINATION ${EQX_INSTALL_BINDIR})
