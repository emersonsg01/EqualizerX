qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(EqualizerX
    main.cpp)

qt_add_qml_module(EqualizerX
    URI EqualizerX
    VERSION 1.0
    QML_FILES
        qml/Main.qml
    SOURCES
        service_client.cpp
        service_client.hpp)

set_target_properties(EqualizerX PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_GUI_IDENTIFIER "studio.tesseract.equalizerx"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

target_link_libraries(EqualizerX PRIVATE
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
    eqx::ipc
    eqx::common)
eqx_configure_target(EqualizerX)
