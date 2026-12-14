include("${lib_root}/cmake/utilities/dependencies/deps_manifest.cmake")
include("${lib_root}/cmake/utilities/targets/executable_target.cmake")

set(sandbox_target ${lib_target}_sandbox)
set(_sandbox_manifest "${CMAKE_CURRENT_LIST_DIR}/deps.json")

if(EXISTS "${_sandbox_manifest}")
    set(_sandbox_opt "${lib_option_prefix}_SANDBOX_ENABLED")
    lcf_deps_manifest_is_satisfied("${_sandbox_manifest}" _sandbox_deps_ready)
    option(${_sandbox_opt} "Build ${sandbox_target} (fetches sandbox/deps.json when enabled)" ${_sandbox_deps_ready})
    if(NOT ${_sandbox_opt})
        message(STATUS "[sandbox] Opt-in target disabled (enable ${_sandbox_opt} in CMake Cache to fetch deps and register EXECUTABLE)")
        return()
    endif()
    lcf_fetch_deps_manifest("${_sandbox_manifest}")
endif()

add_executable(${sandbox_target} EXCLUDE_FROM_ALL sandbox.cpp)
lcf_executable_target(${sandbox_target})
