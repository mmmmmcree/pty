include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../core/compiler_flags.cmake")

# Common compile and runtime settings for executables consuming this library (examples, sandbox, tests).
function(lcf_executable_target target)
    set(_lib_ns "${lib_namespace}")
    if(NOT _lib_ns)
        set(_lib_ns "${lib_package}")
    endif()
    set(_lib_tgt "${lib_target}")
    if(NOT _lib_tgt)
        set(_lib_tgt "${lib_name}")
    endif()

    target_link_libraries(${target} PRIVATE "${_lib_ns}::${_lib_tgt}" ${ARGN})
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    lcf_apply_msvc_conformance(${target})
    lcf_apply_default_warnings(${target})

    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-DFILES=$<TARGET_RUNTIME_DLLS:${target}>"
                "-DDESTINATION=$<TARGET_FILE_DIR:${target}>"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/copy_runtime_dlls.cmake"
            VERBATIM)
    endif()
endfunction()
