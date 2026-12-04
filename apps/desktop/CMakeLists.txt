qt_standard_project_setup(REQUIRES 6.5)
if(QT_KNOWN_POLICY_QTP0001)
    qt_policy(SET QTP0001 NEW) # QML modules under :/qt/qml/
endif()
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW) # qmldir for qml/components and qml/pages
endif()

qt_add_executable(EqualizerX
    main.cpp)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(EqualizerX
    URI EqualizerX
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/components/Card.qml
        qml/components/LevelMeter.qml
        qml/components/NavButton.qml
        qml/components/ParamSlider.qml
        qml/components/Sidebar.qml
        qml/components/SplashOverlay.qml
        qml/components/SyncPulse.qml
        qml/components/TesseractView.qml
        qml/components/EqCurve.qml
        qml/pages/DashboardPage.qml
        qml/pages/DevicesPage.qml
        qml/pages/RoutingPage.qml
        qml/pages/MixerPage.qml
        qml/pages/EqualizerPage.qml
        qml/pages/EffectsPage.qml
        qml/pages/SpatialPage.qml
        qml/pages/PluginsPage.qml
        qml/pages/VisualizerPage.qml
        qml/pages/PresetsPage.qml
        qml/pages/PlayerPage.qml
        qml/pages/DiagnosticsPage.qml
        qml/pages/SettingsPage.qml
        qml/MiniWindow.qml
    RESOURCES
        icons/tesseract_equalizer_256.png
    SOURCES
        app_controller.cpp
        app_controller.hpp
        service_client.cpp
        service_client.hpp)

set_target_properties(EqualizerX PROPERTIES
    OUTPUT_NAME TesseractEqualizer
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_GUI_IDENTIFIER "studio.tesseract.equalizerx"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

target_link_libraries(EqualizerX PRIVATE
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
    Qt6::Widgets
    eqx::ipc
    eqx::common)
eqx_configure_target(EqualizerX)
if(MSVC)
    # Qt headers are third-party code: don't report their warnings. C4702 comes from
    # the optimizer on inlined Qt templates, which /external cannot silence.
    target_compile_options(EqualizerX PRIVATE /external:anglebrackets /external:W0 /wd4702)
endif()

eqx_add_windows_resources(EqualizerX "Tesseract Equalizer")
if(APPLE)
    set_target_properties(EqualizerX PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "Tesseract Equalizer"
                                                MACOSX_BUNDLE_COPYRIGHT "${EQX_AUTHOR}")
    # tesseract_equalizer.icns is generated from tesseract_equalizer.png by the release workflow (iconutil).
    set(_eqx_icns "${PROJECT_SOURCE_DIR}/resources/icons/tesseract_equalizer.icns")
    if(EXISTS "${_eqx_icns}")
        set_source_files_properties("${_eqx_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(EqualizerX PRIVATE "${_eqx_icns}")
        set_target_properties(EqualizerX PROPERTIES MACOSX_BUNDLE_ICON_FILE tesseract_equalizer.icns)
    endif()
endif()

# --- Installation: the app plus the Qt runtime it needs (windeployqt / macdeployqt /
# Linux deploy, driven by Qt's own deployment API).
install(TARGETS EqualizerX
    BUNDLE DESTINATION .
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
qt_generate_deploy_qml_app_script(
    TARGET EqualizerX
    OUTPUT_SCRIPT eqx_deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
    # The MSVC runtime is deployed app-local by InstallRequiredSystemLibraries,
    # so windeployqt must not add vc_redist.x64.exe (~25 MB).
    DEPLOY_TOOL_OPTIONS --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime)
install(SCRIPT "${eqx_deploy_script}")

# Copy the Qt runtime next to the executable so it starts straight from build/bin.
if(WIN32)
    get_target_property(_eqx_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_eqx_qt_bin "${_eqx_qmake}" DIRECTORY)
    find_program(EQX_WINDEPLOYQT windeployqt HINTS "${_eqx_qt_bin}" NO_DEFAULT_PATH)
    if(EQX_WINDEPLOYQT)
        add_custom_command(TARGET EqualizerX POST_BUILD
            COMMAND "${EQX_WINDEPLOYQT}" --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml"
                    --no-translations --no-compiler-runtime --no-system-d3d-compiler
                    --no-opengl-sw "$<TARGET_FILE:EqualizerX>"
            COMMENT "Copiando o runtime do Qt (windeployqt)"
            VERBATIM)
    endif()
endif()
