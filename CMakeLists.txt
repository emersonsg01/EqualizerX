cmake_minimum_required(VERSION 3.24)

project(EqualizerX
    VERSION 0.1.0
    DESCRIPTION "EqualizerX - professional audio equalization and routing by Tesseract Studio"
    LANGUAGES CXX)

set(EQX_COMPANY "Tesseract Studio")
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

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)

find_package(Threads REQUIRED)

add_subdirectory(common)
add_subdirectory(ipc)
add_subdirectory(core)
add_subdirectory(effects)
add_subdirectory(backends)
add_subdirectory(apps/service)
add_subdirectory(apps/cli)

if(EQX_BUILD_UI)
    find_package(Qt6 6.5 QUIET COMPONENTS Quick QuickControls2 Network)
    if(Qt6_FOUND)
        add_subdirectory(apps/desktop)
    else()
        message(WARNING
            "Qt 6.5+ nao encontrado: a interface EqualizerX nao sera compilada. "
            "Defina CMAKE_PREFIX_PATH para a instalacao do Qt (ex.: C:/Qt/6.8.3/msvc2022_64).")
    endif()
endif()

if(EQX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
