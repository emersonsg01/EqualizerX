cmake_minimum_required(VERSION 3.24)

project(EqualizerX
    VERSION 0.1.0
    DESCRIPTION "Tesseract Equalizer - professional audio equalization and routing by Tesseract Studio"
    HOMEPAGE_URL "https://tesseract.studio/equalizerx"
    LANGUAGES CXX)

set(EQX_COMPANY "Tesseract Studio")
set(EQX_PRODUCT_NAME "Tesseract Equalizer")
set(EQX_AUTHOR "Tesseract Studio / Emerson de Souza Gonçalves")
set(EQX_AUTHOR_URL "https://portifolio-henna-omega.vercel.app/")
set(EQX_PLAYER_NAME "Tesseract Player")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    # std::format in libc++ requires macOS 13.3+
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum macOS version" FORCE)
endif()

# Keep every executable side by side so the UI can find and launch the service.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

option(EQX_BUILD_TESTS "Build the EqualizerX unit and integration tests" ON)
option(EQX_BUILD_UI "Build the Qt desktop application (requires Qt 6.5+)" ON)
option(EQX_BUILD_PLUGIN_HOST "Build the VST3 plug-in host (downloads the VST 3 SDK)" ${WIN32})

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(GNUInstallDirs)

find_package(Threads REQUIRED)

if(EQX_BUILD_UI)
    find_package(Qt6 6.5 QUIET COMPONENTS Quick QuickControls2 Network Widgets)
    if(NOT Qt6_FOUND)
        message(WARNING
            "Qt 6.5+ nao encontrado: a interface EqualizerX nao sera compilada. "
            "Defina CMAKE_PREFIX_PATH para a instalacao do Qt (ex.: C:/Qt/6.8.3/msvc2022_64).")
    endif()
endif()

# Where executables are installed. On macOS the service and CLI live inside the
# app bundle, next to the UI, so the UI can start the service.
if(APPLE AND Qt6_FOUND)
    set(EQX_INSTALL_BINDIR "TesseractEqualizer.app/Contents/MacOS")
else()
    set(EQX_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
endif()

add_subdirectory(common)
add_subdirectory(ipc)
add_subdirectory(core)
add_subdirectory(effects)
add_subdirectory(plugins)
add_subdirectory(backends)
add_subdirectory(apps/service)
add_subdirectory(apps/cli)
add_subdirectory(apps/bench)
if(EQX_BUILD_PLUGIN_HOST AND WIN32)
    include(Vst3Sdk)
    add_subdirectory(apps/plugin_host)
endif()
if(Qt6_FOUND)
    add_subdirectory(apps/desktop)
endif()

if(EQX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(Packaging)
