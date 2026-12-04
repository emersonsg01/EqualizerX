# Plug-in inserts (spec section 8). The plug-ins run in EqualizerXPluginHost
# (apps/plugin_host); this library is the service side.
add_library(eqx_plugins STATIC
    include/eqx/plugins/plugin_protocol.hpp
    include/eqx/plugins/plugin_slot.hpp
    src/plugin_slot.cpp)
add_library(eqx::plugins ALIAS eqx_plugins)

target_include_directories(eqx_plugins PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(eqx_plugins
    PUBLIC eqx::dsp
    PRIVATE eqx::common eqx::ipc nlohmann_json::nlohmann_json)
eqx_configure_target(eqx_plugins)
