# Steinberg VST 3 SDK (MIT license since 3.8.0), only the parts a host needs:
# base, pluginterfaces, the hosting helpers - plus the plug-in helpers used by
# the test plug-ins. No examples, no VSTGUI.
#
# Targets: eqx_vst3_hosting (for the plug-in host) and eqx_vst3_plugin (to
# build .vst3 modules, used by the tests).

include(FetchContent)
FetchContent_Declare(vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG v3.8.0_build_66
    GIT_SHALLOW TRUE
    GIT_SUBMODULES base pluginterfaces public.sdk
    SOURCE_SUBDIR do-not-add) # we define our own targets below
FetchContent_MakeAvailable(vst3sdk)

set(VST3_ROOT "${vst3sdk_SOURCE_DIR}")

file(GLOB _vst3_base_sources
    "${VST3_ROOT}/base/source/*.cpp"
    "${VST3_ROOT}/base/thread/source/*.cpp"
    "${VST3_ROOT}/pluginterfaces/base/*.cpp")

add_library(eqx_vst3_base STATIC ${_vst3_base_sources}
    "${VST3_ROOT}/public.sdk/source/common/commoniids.cpp"
    "${VST3_ROOT}/public.sdk/source/common/memorystream.cpp"
    "${VST3_ROOT}/public.sdk/source/common/commonstringconvert.cpp"
    "${VST3_ROOT}/public.sdk/source/common/threadchecker_win32.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/vstinitiids.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/utility/stringconvert.cpp")
target_include_directories(eqx_vst3_base SYSTEM PUBLIC "${VST3_ROOT}")
target_compile_definitions(eqx_vst3_base PUBLIC
    $<IF:$<CONFIG:Debug>,DEVELOPMENT=1,RELEASE=1>)
if(MSVC)
    target_compile_options(eqx_vst3_base PRIVATE /W0 /utf-8)
    target_compile_definitions(eqx_vst3_base PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

add_library(eqx_vst3_hosting STATIC
    "${VST3_ROOT}/public.sdk/source/vst/hosting/connectionproxy.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/hosting/eventlist.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/hosting/hostclasses.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/hosting/module.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/hosting/parameterchanges.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/hosting/processdata.cpp")
if(WIN32)
    target_sources(eqx_vst3_hosting PRIVATE "${VST3_ROOT}/public.sdk/source/vst/hosting/module_win32.cpp")
    target_link_libraries(eqx_vst3_hosting PUBLIC ole32 shell32)
elseif(APPLE)
    target_sources(eqx_vst3_hosting PRIVATE "${VST3_ROOT}/public.sdk/source/vst/hosting/module_mac.mm")
else()
    target_sources(eqx_vst3_hosting PRIVATE "${VST3_ROOT}/public.sdk/source/vst/hosting/module_linux.cpp")
    target_link_libraries(eqx_vst3_hosting PUBLIC dl)
endif()
target_link_libraries(eqx_vst3_hosting PUBLIC eqx_vst3_base)
if(MSVC)
    target_compile_options(eqx_vst3_hosting PRIVATE /W0 /utf-8)
endif()

add_library(eqx_vst3_plugin STATIC
    "${VST3_ROOT}/public.sdk/source/main/pluginfactory.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/vstsinglecomponenteffect.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/vstcomponentbase.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/vstbus.cpp"
    "${VST3_ROOT}/public.sdk/source/vst/vstparameters.cpp"
    "${VST3_ROOT}/public.sdk/source/common/pluginview.cpp")
target_link_libraries(eqx_vst3_plugin PUBLIC eqx_vst3_base)
if(MSVC)
    target_compile_options(eqx_vst3_plugin PRIVATE /W0 /utf-8)
endif()

# The SDK sources are C++17 (u8string changes meaning in C++20).
set_target_properties(eqx_vst3_base eqx_vst3_hosting eqx_vst3_plugin PROPERTIES CXX_STANDARD 17)

# Builds a .vst3 module (a shared library with the .vst3 suffix).
function(eqx_add_vst3_module target)
    add_library(${target} MODULE ${ARGN}
        "${VST3_ROOT}/public.sdk/source/main/dllmain.cpp"
        "${VST3_ROOT}/public.sdk/source/main/moduleinit.cpp")
    target_link_libraries(${target} PRIVATE eqx_vst3_plugin)
    set_target_properties(${target} PROPERTIES
        SUFFIX ".vst3"
        PREFIX ""
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/vst3")
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endfunction()
