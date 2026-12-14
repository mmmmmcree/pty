include_guard(GLOBAL)
include(ExternalProject)

# Register an on-demand (EXCLUDE_FROM_ALL) deferred sub-build rooted at ${lib_root}.
# External dependencies are fetched only when one of the registered targets is explicitly built.
function(lcf_defer_subbuild)
    cmake_parse_arguments(ARG "" "TARGET;BUILD_TARGET;WORK_DIR" "SUB_OPTIONS;PACKAGES;FORWARD_TARGETS;FORWARD_PREFIXES" ${ARGN})
    if(NOT ARG_TARGET)
        message(FATAL_ERROR "lcf_defer_subbuild requires TARGET")
    endif()
    if(NOT ARG_BUILD_TARGET)
        set(ARG_BUILD_TARGET "${ARG_TARGET}")
    endif()
    if(NOT ARG_WORK_DIR)
        set(ARG_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    endif()

    set(target "${ARG_TARGET}")
    set(build_dir "${ARG_WORK_DIR}/build")
    set(arguments)
    if(DEFINED BUILD_SHARED_LIBS)
        list(APPEND arguments -DBUILD_SHARED_LIBS:BOOL=${BUILD_SHARED_LIBS})
    endif()

    # Do not forward FETCHCONTENT_BASE_DIR: each subbuild keeps its own _deps/ to avoid
    # concurrent *-subbuild collisions with the parent build.
    set(_forward_patterns
        "${lib_option_prefix}_USE_MODULES"
        "FETCHCONTENT_SOURCE_DIR_.*"
        "FETCHCONTENT_(FULLY|UPDATES)_DISCONNECTED"
        "CMAKE_(C|CXX|OBJCXX)_COMPILER"
        "CMAKE_(C|CXX|OBJCXX)_COMPILER_LAUNCHER"
        "CMAKE_(C|CXX|OBJCXX)_COMPILER_TARGET"
        "CMAKE_(C|CXX|OBJCXX)_FLAGS(|_[A-Z0-9_]+)"
        "CMAKE_(EXE|SHARED)_LINKER_FLAGS(|_[A-Z0-9_]+)"
        "CMAKE_MAKE_PROGRAM"
        "CMAKE_TOOLCHAIN_FILE"
        "CMAKE_MSVC_RUNTIME_LIBRARY"
        "CMAKE_CXX_STANDARD"
        "CMAKE_POSITION_INDEPENDENT_CODE"
        "CMAKE_POLICY_VERSION_MINIMUM"
        "CMAKE_FIND_ROOT_PATH"
        "CMAKE_SYSROOT"
        "CMAKE_OSX_.*"
    )
    get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(_is_multi_config)
        list(APPEND _forward_patterns "CMAKE_CONFIGURATION_TYPES")
    else()
        list(APPEND _forward_patterns "CMAKE_BUILD_TYPE")
    endif()
    foreach(prefix IN LISTS ARG_FORWARD_PREFIXES)
        list(APPEND _forward_patterns "${prefix}.*")
    endforeach()
    list(JOIN _forward_patterns "|" _joined_patterns)
    set(forward_regex "^(${_joined_patterns})$")

    get_cmake_property(variables VARIABLES)
    list(REMOVE_DUPLICATES variables)
    foreach(variable IN LISTS variables)
        if(variable MATCHES "${forward_regex}" AND NOT variable MATCHES "_INIT$")
            get_property(_var_type CACHE "${variable}" PROPERTY TYPE)
            if(NOT _var_type OR _var_type STREQUAL "UNINITIALIZED" OR _var_type STREQUAL "INTERNAL")
                set(_var_type STRING)
            endif()
            string(REPLACE ";" "|" value "${${variable}}")
            list(APPEND arguments "-D${variable}:${_var_type}=${value}")
        endif()
    endforeach()

    set(packages ${lib_dependency_packages} ${ARG_PACKAGES})
    foreach(package IN LISTS packages)
        foreach(suffix DIR ROOT)
            set(variable ${package}_${suffix})
            if(DEFINED ${variable} AND NOT "${${variable}}" MATCHES "-NOTFOUND$")
                string(REPLACE ";" "|" value "${${variable}}")
                list(APPEND arguments "-D${variable}:PATH=${value}")
            endif()
        endforeach()
    endforeach()

    string(REPLACE ";" "|" parent_targets "${lib_external_dependency_targets}")
    if(parent_targets)
        list(APPEND arguments
            "-D${lib_option_prefix}_PARENT_DEPENDENCY_TARGETS:STRING=${parent_targets}")
    endif()

    set(prefix_items)
    if(lib_dependency_prefix)
        list(APPEND prefix_items ${lib_dependency_prefix})
    endif()
    if(CMAKE_PREFIX_PATH)
        list(APPEND prefix_items ${CMAKE_PREFIX_PATH})
    endif()
    if(prefix_items)
        string(REPLACE ";" "|" prefix_path "${prefix_items}")
        list(APPEND arguments "-DCMAKE_PREFIX_PATH:STRING=${prefix_path}")
    endif()

    list(APPEND arguments
        -D${lib_option_prefix}_INSTALL:BOOL=OFF
        -D${lib_option_prefix}_IN_MAIN_BUILD:BOOL=ON
        -D${lib_option_prefix}_BUILD_TESTS:BOOL=OFF
        -D${lib_option_prefix}_BUILD_EXAMPLES:BOOL=OFF
        -D${lib_option_prefix}_BUILD_SANDBOX:BOOL=OFF
        ${ARG_SUB_OPTIONS})

    set(dependency_target)
    if(TARGET ${lib_target}_install_dependencies)
        set(dependency_target ${lib_target}_install_dependencies)
    endif()

    set(step_targets_arg)
    if(ARG_FORWARD_TARGETS)
        set(step_targets_arg STEP_TARGETS configure)
    endif()

    set(config_args)
    if(_is_multi_config)
        set(config_args --config "$<CONFIG>")
    endif()

    ExternalProject_Add(${target}_project
        SOURCE_DIR "${lib_root}"
        BINARY_DIR "${build_dir}"
        PREFIX "${ARG_WORK_DIR}/project"
        DOWNLOAD_COMMAND "" UPDATE_COMMAND "" INSTALL_COMMAND ""
        CMAKE_GENERATOR "${CMAKE_GENERATOR}"
        CMAKE_GENERATOR_PLATFORM "${CMAKE_GENERATOR_PLATFORM}"
        CMAKE_GENERATOR_TOOLSET "${CMAKE_GENERATOR_TOOLSET}"
        CMAKE_GENERATOR_INSTANCE "${CMAKE_GENERATOR_INSTANCE}"
        LIST_SEPARATOR |
        CMAKE_ARGS --no-warn-unused-cli ${arguments}
        DEPENDS ${dependency_target}
        EXCLUDE_FROM_ALL TRUE
        ${step_targets_arg}
        CONFIGURE_HANDLED_BY_BUILD TRUE BUILD_ALWAYS TRUE
        BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR>
            ${config_args} --target ${ARG_BUILD_TARGET}
        USES_TERMINAL_CONFIGURE TRUE USES_TERMINAL_BUILD TRUE)

    add_custom_target(${target} DEPENDS ${target}_project)

    foreach(forward_target IN LISTS ARG_FORWARD_TARGETS)
        add_custom_target(${forward_target}
            COMMAND "${CMAKE_COMMAND}" --build "${build_dir}"
                ${config_args} --target ${forward_target}
            DEPENDS ${target}_project-configure
            USES_TERMINAL VERBATIM)
    endforeach()
endfunction()
