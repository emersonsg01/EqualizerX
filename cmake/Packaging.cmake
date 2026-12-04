# Installation extras and CPack configuration (spec section 19).
#
# Windows: Inno Setup installer built by packaging/windows/build-installer.ps1
# macOS:   .dmg (CPack DragNDrop) of TesseractEqualizer.app
# Linux:   .deb (CPack) and AppImage (linuxdeploy, see .github/workflows/release.yml)

# MSVC runtime next to the executables (app-local deployment, no vc_redist needed).
if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
    include(InstallRequiredSystemLibraries)
endif()

# Linux desktop integration.
if(UNIX AND NOT APPLE)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/studio.tesseract.TesseractEqualizer.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES "${PROJECT_SOURCE_DIR}/resources/icons/tesseract_equalizer.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
            RENAME "studio.tesseract.TesseractEqualizer.png")
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/tesseract-equalizer.service"
            DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/systemd/user")
endif()

set(CPACK_PACKAGE_NAME "tesseract-equalizer")
set(CPACK_PACKAGE_VENDOR "${EQX_COMPANY}")
set(CPACK_PACKAGE_CONTACT "${EQX_COMPANY}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Equalizador e roteador de audio profissional")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_STRIP_FILES ON)

if(APPLE)
    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_PACKAGE_FILE_NAME "TesseractEqualizer-${PROJECT_VERSION}-macos")
    set(CPACK_DMG_VOLUME_NAME "Tesseract Equalizer")
elseif(UNIX)
    set(CPACK_GENERATOR "DEB;TGZ")
    set(CPACK_PACKAGE_FILE_NAME "tesseract-equalizer-${PROJECT_VERSION}-linux-x86_64")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/opt/tesseract-equalizer")
    set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "pipewire")
else()
    set(CPACK_GENERATOR "ZIP")
    set(CPACK_PACKAGE_FILE_NAME "TesseractEqualizer-${PROJECT_VERSION}-windows-x64-portable")
endif()

include(CPack)
