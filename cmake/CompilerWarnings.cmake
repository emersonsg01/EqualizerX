# Project-wide compiler settings applied per target.
function(eqx_configure_target target)
    if(MSVC)
        # C4324: padding from alignas() is intentional (avoids false sharing in lock-free code)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /wd4324)
        # getenv & co. are used read-only; the _s variants are not portable
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()

    if(WIN32)
        target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
    endif()
endfunction()
