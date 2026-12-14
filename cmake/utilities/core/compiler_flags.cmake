include_guard(GLOBAL)

# Centralized compiler warning and conformance flags across MSVC, clang-cl, Clang, AppleClang, and GCC.

function(lcf_apply_default_warnings target)
    if(MSVC)
        # Covers both MSVC (cl) and Windows clang-cl (MSVC frontend).
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/utf-8>")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra>")
    endif()
endfunction()

function(lcf_apply_msvc_conformance target)
    if(NOT MSVC)
        return()
    endif()
    get_target_property(_target_type ${target} TYPE)
    if(_target_type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()
    # Keep MSVC conformance flags PRIVATE so downstream consumers' preprocessors are not altered transitively.
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus;/Zc:preprocessor>")
endfunction()
