# Standalone CMake script (-P) to fetch a single Git dependency atomically with clear progress
# and actionable network error diagnostics. Invoked directly for a single dependency (live stream)
# or concurrently via `cmake --build --parallel` for multiple dependencies.

foreach(_req IN ITEMS DEP_NAME DEP_UPPER GIT_REPO GIT_TAG DEST_DIR GIT_EXECUTABLE)
    if(NOT DEFINED ${_req} OR "${${_req}}" STREQUAL "")
        message(FATAL_ERROR "fetch_git_dep.cmake requires -D${_req}=<value>")
    endif()
endforeach()

if(NOT DEFINED INDEX_LABEL OR "${INDEX_LABEL}" STREQUAL "")
    set(_prefix "[deps]")
else()
    set(_prefix "[deps ${INDEX_LABEL}]")
endif()

function(_lcf_fail_git summary detail)
    if(NOT detail)
        set(detail "unknown git error")
    endif()
    message(FATAL_ERROR
        "${_prefix} ${summary}\n"
        "  Error: ${detail}\n"
        "  Hint: check your network/Git proxy settings, or provide a local checkout via:\n"
        "        -DFETCHCONTENT_SOURCE_DIR_${DEP_UPPER}=<path-to-local-source>")
endfunction()

message(STATUS "${_prefix} Checking remote '${DEP_NAME}' (${GIT_REPO})...")
execute_process(
    COMMAND "${GIT_EXECUTABLE}" -c http.lowSpeedLimit=1000 -c http.lowSpeedTime=15 ls-remote --heads --tags "${GIT_REPO}"
    TIMEOUT 20
    RESULT_VARIABLE _rc
    OUTPUT_QUIET
    ERROR_VARIABLE _stderr
    ERROR_STRIP_TRAILING_WHITESPACE
)
if(NOT _rc STREQUAL "0")
    set(_detail "${_stderr}")
    if(NOT _detail)
        set(_detail "${_rc}")
    endif()
    _lcf_fail_git("Failed to reach '${DEP_NAME}' remote repository: ${GIT_REPO}" "${_detail}")
endif()

set(_tmp_dir "${DEST_DIR}.tmp")
if(EXISTS "${_tmp_dir}")
    file(REMOVE_RECURSE "${_tmp_dir}")
endif()
get_filename_component(_parent_dir "${DEST_DIR}" DIRECTORY)
file(MAKE_DIRECTORY "${_parent_dir}")

if(GIT_SHALLOW)
    message(STATUS "${_prefix} Cloning '${DEP_NAME}' @ ${GIT_TAG} (shallow, single-branch)...")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}"
            -c advice.detachedHead=false
            -c http.lowSpeedLimit=1000
            -c http.lowSpeedTime=30
            clone --depth 1 --branch "${GIT_TAG}" --single-branch --progress
            "${GIT_REPO}" "${_tmp_dir}"
        RESULT_VARIABLE _rc
    )
    if(NOT _rc STREQUAL "0")
        file(REMOVE_RECURSE "${_tmp_dir}")
        _lcf_fail_git("Failed to shallow-clone '${DEP_NAME}' @ ${GIT_TAG} from ${GIT_REPO}" "git clone exited with ${_rc}")
    endif()
else()
    message(STATUS "${_prefix} Cloning '${DEP_NAME}' @ ${GIT_TAG}...")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}"
            -c advice.detachedHead=false
            -c http.lowSpeedLimit=1000
            -c http.lowSpeedTime=30
            clone --no-checkout --progress
            "${GIT_REPO}" "${_tmp_dir}"
        RESULT_VARIABLE _rc
    )
    if(NOT _rc STREQUAL "0")
        file(REMOVE_RECURSE "${_tmp_dir}")
        _lcf_fail_git("Failed to clone '${DEP_NAME}' from ${GIT_REPO}" "git clone exited with ${_rc}")
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${_tmp_dir}" -c advice.detachedHead=false checkout --detach "${GIT_TAG}"
        RESULT_VARIABLE _rc
    )
    if(NOT _rc STREQUAL "0")
        file(REMOVE_RECURSE "${_tmp_dir}")
        _lcf_fail_git("Failed to checkout '${DEP_NAME}' @ ${GIT_TAG}" "git checkout exited with ${_rc}")
    endif()
endif()

if(EXISTS "${_tmp_dir}/.gitmodules")
    message(STATUS "${_prefix} Updating submodules for '${DEP_NAME}'...")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${_tmp_dir}"
            -c http.lowSpeedLimit=1000
            -c http.lowSpeedTime=30
            submodule update --recursive --init
        RESULT_VARIABLE _rc
    )
    if(NOT _rc STREQUAL "0")
        file(REMOVE_RECURSE "${_tmp_dir}")
        _lcf_fail_git("Failed to update submodules for '${DEP_NAME}'" "git submodule update exited with ${_rc}")
    endif()
endif()

if(EXISTS "${DEST_DIR}")
    file(REMOVE_RECURSE "${DEST_DIR}")
endif()
file(RENAME "${_tmp_dir}" "${DEST_DIR}")
message(STATUS "${_prefix} Fetched '${DEP_NAME}' @ ${GIT_TAG} -> ${DEST_DIR}")
