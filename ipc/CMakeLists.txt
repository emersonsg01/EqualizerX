add_library(eqx_ipc STATIC
    include/eqx/ipc/endpoint.hpp
    include/eqx/ipc/line_buffer.hpp
    include/eqx/ipc/local_client.hpp
    include/eqx/ipc/local_server.hpp
    src/endpoint.cpp
    src/line_buffer.cpp
    src/platform_io.hpp)
add_library(eqx::ipc ALIAS eqx_ipc)

if(WIN32)
    target_sources(eqx_ipc PRIVATE src/local_server_win.cpp src/local_client_win.cpp)
else()
    target_sources(eqx_ipc PRIVATE src/local_server_posix.cpp src/local_client_posix.cpp)
endif()

target_include_directories(eqx_ipc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(eqx_ipc PUBLIC eqx::common)
eqx_configure_target(eqx_ipc)
