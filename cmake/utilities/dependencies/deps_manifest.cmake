include_guard(GLOBAL)
include(FetchContent)

# Generic loader for local deps.json manifests.
# Features:
#   - Deduplicates repeated dependencies within the same build tree and detects spec conflicts.
#   - Reuses cached local Git checkouts directly via FETCHCONTENT_SOURCE_DIR_* (never re-clones).
#   - Fetches multiple missing Git dependencies in parallel (and streams live progress for single deps)
#     using fast --single-branch shallow clones, atomic staging, and actionable network error hints.
#   - Isolates fetched dependencies with EXCLUDE_FROM_ALL + SYSTEM.

function(_lcf_read_manifest_json manifest_file json_out count_out)
    if(NOT EXISTS "${manifest_file}")
        set(${json_out} "" PARENT_SCOPE)
        set(${count_out} 0 PARENT_SCOPE)
        return()
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest_file}")
    file(READ "${manifest_file}" _json)
    string(JSON _deps_len ERROR_VARIABLE _err LENGTH "${_json}" dependencies)
    if(_err)
        message(FATAL_ERROR "${manifest_file}: missing or invalid 'dependencies' object (${_err})")
    endif()
    set(${json_out} "${_json}" PARENT_SCOPE)
    set(${count_out} "${_deps_len}" PARENT_SCOPE)
endfunction()

function(_lcf_try_find_dep_target dep_upper target package found_out)
    if(target AND TARGET "${target}")
        set(${found_out} TRUE PARENT_SCOPE)
        return()
    endif()
    if(target AND package AND NOT FETCHCONTENT_SOURCE_DIR_${dep_upper})
        find_package(${package} CONFIG QUIET)
        if(TARGET "${target}")
            set(${found_out} TRUE PARENT_SCOPE)
            return()
        endif()
    endif()
    set(${found_out} FALSE PARENT_SCOPE)
endfunction()

function(_lcf_ensure_cached_git_ref src_dir git_tag out_var)
    if(NOT EXISTS "${src_dir}/.git")
        set(${out_var} FALSE PARENT_SCOPE)
        return()
    endif()
    find_package(Git QUIET)
    if(NOT GIT_EXECUTABLE)
        set(${out_var} FALSE PARENT_SCOPE)
        return()
    endif()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${src_dir}" rev-parse --verify -q "${git_tag}^{commit}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _target_sha
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT _rc STREQUAL "0" OR NOT _target_sha)
        set(${out_var} FALSE PARENT_SCOPE)
        return()
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${src_dir}" rev-parse --verify -q HEAD
        RESULT_VARIABLE _head_rc
        OUTPUT_VARIABLE _head_sha
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT _head_rc STREQUAL "0" OR NOT _head_sha STREQUAL _target_sha)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${src_dir}" -c advice.detachedHead=false checkout --detach "${git_tag}"
            RESULT_VARIABLE _co_rc
            OUTPUT_QUIET ERROR_QUIET
        )
        if(NOT _co_rc STREQUAL "0")
            set(${out_var} FALSE PARENT_SCOPE)
            return()
        endif()
    endif()

    set(${out_var} TRUE PARENT_SCOPE)
endfunction()

function(_lcf_prefetch_git_deps fc_base prefetch_indices total_count)
    list(LENGTH prefetch_indices _count)
    if(_count EQUAL 0)
        return()
    endif()

    find_package(Git QUIET)
    if(NOT GIT_EXECUTABLE)
        message(FATAL_ERROR "[deps] Git is required to fetch dependencies, but git was not found in PATH.")
    endif()

    set(_fetch_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/fetch_git_dep.cmake")

    if(_count EQUAL 1)
        list(GET prefetch_indices 0 _i)
        set(_step_idx ${_i})
        math(EXPR _step "${_step_idx} + 1")
        execute_process(
            COMMAND "${CMAKE_COMMAND}"
                "-DDEP_NAME=${_dep_name_${_i}}"
                "-DDEP_UPPER=${_dep_upper_${_i}}"
                "-DGIT_REPO=${_dep_repo_${_i}}"
                "-DGIT_TAG=${_dep_tag_${_i}}"
                "-DGIT_SHALLOW=${_dep_shallow_${_i}}"
                "-DDEST_DIR=${fc_base}/${_dep_key_${_i}}-src"
                "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
                "-DINDEX_LABEL=${_step}/${total_count}"
                -P "${_fetch_script}"
            RESULT_VARIABLE _rc
        )
        if(NOT _rc STREQUAL "0")
            message(FATAL_ERROR "[deps ${_step}/${total_count}] Failed to fetch '${_dep_name_${_i}}'.")
        endif()
        return()
    endif()

    message(STATUS "[deps] Fetching ${_count} dependencies in parallel:")
    set(_prefetch_dir "${fc_base}/_lcf_prefetch")
    set(_prefetch_src "${_prefetch_dir}/src")
    set(_prefetch_bin "${_prefetch_dir}/build")
    file(MAKE_DIRECTORY "${_prefetch_src}")

    set(_cmakelists "cmake_minimum_required(VERSION 3.28)\nproject(lcf_deps_prefetch LANGUAGES NONE)\n")
    foreach(_i IN LISTS prefetch_indices)
        math(EXPR _step "${_i} + 1")
        set(_mode "")
        if(_dep_shallow_${_i})
            set(_mode " (shallow)")
        endif()
        message(STATUS "[deps ${_step}/${total_count}]   ${_dep_name_${_i}} <- ${_dep_repo_${_i}} @ ${_dep_tag_${_i}}${_mode}")
        string(APPEND _cmakelists
            "add_custom_target(fetch_${_dep_key_${_i}} ALL\n"
            "    COMMAND \"${CMAKE_COMMAND}\"\n"
            "        \"-DDEP_NAME=${_dep_name_${_i}}\"\n"
            "        \"-DDEP_UPPER=${_dep_upper_${_i}}\"\n"
            "        \"-DGIT_REPO=${_dep_repo_${_i}}\"\n"
            "        \"-DGIT_TAG=${_dep_tag_${_i}}\"\n"
            "        \"-DGIT_SHALLOW=${_dep_shallow_${_i}}\"\n"
            "        \"-DDEST_DIR=${fc_base}/${_dep_key_${_i}}-src\"\n"
            "        \"-DGIT_EXECUTABLE=${GIT_EXECUTABLE}\"\n"
            "        \"-DINDEX_LABEL=${_step}/${total_count}\"\n"
            "        -P \"${_fetch_script}\"\n"
            "    COMMENT \"[deps ${_step}/${total_count}] Fetching '${_dep_name_${_i}}' @ ${_dep_tag_${_i}}\"\n"
            "    VERBATIM\n"
            ")\n"
        )
    endforeach()

    file(WRITE "${_prefetch_src}/CMakeLists.txt" "${_cmakelists}")

    set(_gen_args -G "${CMAKE_GENERATOR}")
    set(_build_cfg_args)
    if(CMAKE_GENERATOR MATCHES "Ninja")
        set(_gen_args -G "Ninja")
        if(CMAKE_MAKE_PROGRAM)
            list(APPEND _gen_args "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}")
        endif()
    else()
        get_property(_is_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
        if(_is_multi)
            set(_build_cfg_args --config Debug)
        endif()
    endif()

    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${_prefetch_src}" -B "${_prefetch_bin}" ${_gen_args}
        RESULT_VARIABLE _cfg_rc
        OUTPUT_QUIET
        ERROR_VARIABLE _cfg_err
    )
    if(NOT _cfg_rc STREQUAL "0")
        message(FATAL_ERROR "[deps] Failed to configure parallel prefetch helper:\n${_cfg_err}")
    endif()

    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${_prefetch_bin}" ${_build_cfg_args} --parallel ${_count}
        RESULT_VARIABLE _build_rc
    )
    file(REMOVE_RECURSE "${_prefetch_dir}")
    if(NOT _build_rc STREQUAL "0")
        message(FATAL_ERROR "[deps] One or more parallel dependency fetches failed (see errors above).")
    endif()
endfunction()

# Returns TRUE only when every dependency in manifest_file is already available without calling FetchContent.
function(lcf_deps_manifest_is_satisfied manifest_file out_var)
    _lcf_read_manifest_json("${manifest_file}" _json _deps_len)
    if(_deps_len EQUAL 0)
        set(${out_var} TRUE PARENT_SCOPE)
        return()
    endif()

    math(EXPR _last "${_deps_len} - 1")
    foreach(_idx RANGE 0 ${_last})
        string(JSON _dep_name MEMBER "${_json}" dependencies ${_idx})
        string(TOLOWER "${_dep_name}" _dep_key)
        string(TOUPPER "${_dep_name}" _dep_upper)
        string(JSON _target ERROR_VARIABLE _target_err GET "${_json}" dependencies "${_dep_name}" target)
        string(JSON _package ERROR_VARIABLE _pkg_err GET "${_json}" dependencies "${_dep_name}" package)
        if(_target_err)
            set(_target "")
        endif()
        if(_pkg_err)
            set(_package "")
        endif()

        if(_target)
            _lcf_try_find_dep_target("${_dep_upper}" "${_target}" "${_package}" _found)
            if(NOT _found)
                set(${out_var} FALSE PARENT_SCOPE)
                return()
            endif()
        else()
            get_property(_cached_src GLOBAL PROPERTY "LCF_DEP_SOURCE_DIR_${_dep_key}")
            if(NOT _cached_src)
                set(${out_var} FALSE PARENT_SCOPE)
                return()
            endif()
        endif()
    endforeach()
    set(${out_var} TRUE PARENT_SCOPE)
endfunction()

function(lcf_read_deps_packages manifest_file out_var)
    set(_packages)
    _lcf_read_manifest_json("${manifest_file}" _json _deps_len)
    if(_deps_len EQUAL 0)
        set(${out_var} "${_packages}" PARENT_SCOPE)
        return()
    endif()

    math(EXPR _last "${_deps_len} - 1")
    foreach(_idx RANGE 0 ${_last})
        string(JSON _dep_name MEMBER "${_json}" dependencies ${_idx})
        string(JSON _pkg ERROR_VARIABLE _pkg_err GET "${_json}" dependencies "${_dep_name}" package)
        if(NOT _pkg_err AND _pkg)
            list(APPEND _packages "${_pkg}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES _packages)
    set(${out_var} "${_packages}" PARENT_SCOPE)
endfunction()

function(lcf_fetch_deps_manifest manifest_file)
    _lcf_read_manifest_json("${manifest_file}" _json _deps_len)
    if(_deps_len EQUAL 0)
        return()
    endif()

    set(_fc_base "${CMAKE_BINARY_DIR}/_deps")
    if(FETCHCONTENT_BASE_DIR)
        set(_fc_base "${FETCHCONTENT_BASE_DIR}")
    endif()

    set(_active_indices)
    set(_git_prefetch_indices)

    # Pass 1: parse, validate, deduplicate, and classify each dependency.
    math(EXPR _last "${_deps_len} - 1")
    foreach(_idx RANGE 0 ${_last})
        math(EXPR _step "${_idx} + 1")
        string(JSON _dep_name MEMBER "${_json}" dependencies ${_idx})
        string(TOLOWER "${_dep_name}" _dep_key)
        string(TOUPPER "${_dep_name}" _dep_upper)

        set(_dep_name_${_idx} "${_dep_name}")
        set(_dep_key_${_idx} "${_dep_key}")
        set(_dep_upper_${_idx} "${_dep_upper}")
        set(_dep_is_git_${_idx} FALSE)
        set(_dep_shallow_${_idx} FALSE)
        set(_dep_local_src_${_idx} "")
        set(_dep_declare_args_${_idx})

        string(JSON _repo ERROR_VARIABLE _repo_err GET "${_json}" dependencies "${_dep_name}" git_repository)
        string(JSON _tag ERROR_VARIABLE _tag_err GET "${_json}" dependencies "${_dep_name}" git_tag)
        string(JSON _url ERROR_VARIABLE _url_err GET "${_json}" dependencies "${_dep_name}" url)
        string(JSON _url_hash ERROR_VARIABLE _hash_err GET "${_json}" dependencies "${_dep_name}" url_hash)

        if(NOT _repo_err AND NOT _tag_err AND _repo AND _tag)
            set(_dep_is_git_${_idx} TRUE)
            set(_dep_repo_${_idx} "${_repo}")
            set(_dep_tag_${_idx} "${_tag}")
            set(_spec "git:${_repo}@${_tag}")
            list(APPEND _dep_declare_args_${_idx} GIT_REPOSITORY "${_repo}" GIT_TAG "${_tag}")
            string(JSON _shallow ERROR_VARIABLE _shallow_err GET "${_json}" dependencies "${_dep_name}" git_shallow)
            if(NOT _shallow_err AND _shallow)
                set(_dep_shallow_${_idx} TRUE)
                list(APPEND _dep_declare_args_${_idx} GIT_SHALLOW TRUE)
            endif()
        elseif(NOT _url_err AND _url)
            set(_dep_url_${_idx} "${_url}")
            set(_spec "url:${_url}")
            list(APPEND _dep_declare_args_${_idx} URL "${_url}")
            if(NOT _hash_err AND _url_hash)
                string(APPEND _spec "#${_url_hash}")
                list(APPEND _dep_declare_args_${_idx} URL_HASH "${_url_hash}")
            endif()
        else()
            message(FATAL_ERROR
                "${manifest_file}: dependency '${_dep_name}' requires non-empty 'git_repository' + 'git_tag' or 'url'")
        endif()

        string(JSON _subdir ERROR_VARIABLE _subdir_err GET "${_json}" dependencies "${_dep_name}" source_subdir)
        if(NOT _subdir_err AND _subdir)
            string(APPEND _spec "::${_subdir}")
            list(APPEND _dep_declare_args_${_idx} SOURCE_SUBDIR "${_subdir}")
        endif()

        set(_dep_var_keys_${_idx})
        string(JSON _vars_len ERROR_VARIABLE _vars_err LENGTH "${_json}" dependencies "${_dep_name}" cmake_vars)
        if(NOT _vars_err AND _vars_len GREATER 0)
            math(EXPR _vars_last "${_vars_len} - 1")
            foreach(_v_idx RANGE 0 ${_vars_last})
                string(JSON _v_name MEMBER "${_json}" dependencies "${_dep_name}" cmake_vars ${_v_idx})
                list(APPEND _dep_var_keys_${_idx} "${_v_name}")
            endforeach()
            list(SORT _dep_var_keys_${_idx})
            foreach(_v_name IN LISTS _dep_var_keys_${_idx})
                string(JSON _v_val GET "${_json}" dependencies "${_dep_name}" cmake_vars "${_v_name}")
                string(APPEND _spec "|var:${_v_name}=${_v_val}")
            endforeach()
        endif()

        get_property(_prev_spec GLOBAL PROPERTY "LCF_DEP_SPEC_${_dep_key}")
        if(_prev_spec)
            if(NOT _prev_spec STREQUAL _spec)
                get_property(_prev_origin GLOBAL PROPERTY "LCF_DEP_ORIGIN_${_dep_key}")
                message(FATAL_ERROR
                    "Dependency '${_dep_name}' conflict:\n"
                    "  ${_prev_origin}: ${_prev_spec}\n"
                    "  ${manifest_file}: ${_spec}")
            endif()
            get_property(_cached_src GLOBAL PROPERTY "LCF_DEP_SOURCE_DIR_${_dep_key}")
            if(_cached_src)
                set(${_dep_name}_SOURCE_DIR "${_cached_src}" PARENT_SCOPE)
            endif()
            continue()
        endif()

        set_property(GLOBAL PROPERTY "LCF_DEP_SPEC_${_dep_key}" "${_spec}")
        set_property(GLOBAL PROPERTY "LCF_DEP_ORIGIN_${_dep_key}" "${manifest_file}")

        string(JSON _target ERROR_VARIABLE _target_err GET "${_json}" dependencies "${_dep_name}" target)
        string(JSON _package ERROR_VARIABLE _pkg_err GET "${_json}" dependencies "${_dep_name}" package)
        if(_target_err)
            set(_target "")
        endif()
        if(_pkg_err)
            set(_package "")
        endif()
        if(_target)
            _lcf_try_find_dep_target("${_dep_upper}" "${_target}" "${_package}" _found)
            if(_found)
                message(STATUS "[deps ${_step}/${_deps_len}] Using installed '${_dep_name}' (${_target})")
                continue()
            endif()
        endif()

        list(APPEND _active_indices ${_idx})

        set(_dep_user_src_${_idx} FALSE)
        if(FETCHCONTENT_SOURCE_DIR_${_dep_upper})
            set(_dep_user_src_${_idx} TRUE)
            set(_dep_local_src_${_idx} "${FETCHCONTENT_SOURCE_DIR_${_dep_upper}}")
            message(STATUS "[deps ${_step}/${_deps_len}] Using local source '${_dep_name}': ${_dep_local_src_${_idx}}")
        elseif(FETCHCONTENT_FULLY_DISCONNECTED)
            message(STATUS "[deps ${_step}/${_deps_len}] Using offline source '${_dep_name}' (FETCHCONTENT_FULLY_DISCONNECTED=ON)")
        elseif(_dep_is_git_${_idx})
            set(_expected_src "${_fc_base}/${_dep_key}-src")
            _lcf_ensure_cached_git_ref("${_expected_src}" "${_dep_tag_${_idx}}" _is_cached)
            if(_is_cached)
                set(_dep_local_src_${_idx} "${_expected_src}")
                message(STATUS "[deps ${_step}/${_deps_len}] Using cached '${_dep_name}' @ ${_dep_tag_${_idx}} (${_expected_src})")
            else()
                list(APPEND _git_prefetch_indices ${_idx})
            endif()
        endif()
    endforeach()

    # Pass 2: fetch all missing Git dependencies (parallel when >= 2, live-streamed when 1).
    list(LENGTH _git_prefetch_indices _git_prefetch_count)
    if(_git_prefetch_count GREATER 0)
        _lcf_prefetch_git_deps("${_fc_base}" "${_git_prefetch_indices}" "${_deps_len}")
        foreach(_idx IN LISTS _git_prefetch_indices)
            set(_dep_local_src_${_idx} "${_fc_base}/${_dep_key_${_idx}}-src")
        endforeach()
    endif()

    # Pass 3: register each active dependency in the build tree (cached/prefetched Git deps bypass subbuild).
    foreach(_idx IN LISTS _active_indices)
        math(EXPR _step "${_idx} + 1")
        set(_dep_name "${_dep_name_${_idx}}")
        set(_dep_key "${_dep_key_${_idx}}")
        set(_dep_upper "${_dep_upper_${_idx}}")

        set(_is_url_fetch FALSE)
        if(NOT _dep_local_src_${_idx} AND NOT _dep_is_git_${_idx} AND NOT FETCHCONTENT_FULLY_DISCONNECTED)
            set(_is_url_fetch TRUE)
            message(STATUS "[deps ${_step}/${_deps_len}] Downloading '${_dep_name}' from ${_dep_url_${_idx}}...")
        elseif(_dep_local_src_${_idx} AND EXISTS "${_dep_local_src_${_idx}}/CMakeLists.txt")
            message(STATUS "[deps ${_step}/${_deps_len}] Configuring '${_dep_name}'...")
        endif()

        block()
            set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
            set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
            set(BUILD_SHARED_LIBS OFF)
            if(_is_url_fetch)
                set(FETCHCONTENT_QUIET OFF)
            endif()
            if(_dep_local_src_${_idx} AND NOT _dep_user_src_${_idx})
                set(FETCHCONTENT_SOURCE_DIR_${_dep_upper} "${_dep_local_src_${_idx}}")
            endif()
            foreach(_v_name IN LISTS _dep_var_keys_${_idx})
                string(JSON _v_val GET "${_json}" dependencies "${_dep_name}" cmake_vars "${_v_name}")
                set(${_v_name} "${_v_val}")
            endforeach()
            FetchContent_Declare(${_dep_key} ${_dep_declare_args_${_idx}} EXCLUDE_FROM_ALL SYSTEM)
            FetchContent_MakeAvailable(${_dep_key})
            if(_dep_local_src_${_idx} AND NOT _dep_user_src_${_idx})
                unset(FETCHCONTENT_SOURCE_DIR_${_dep_upper} CACHE)
            endif()
        endblock()

        FetchContent_GetProperties(${_dep_key} SOURCE_DIR _dep_source_dir)
        if(_dep_source_dir)
            set_property(GLOBAL PROPERTY "LCF_DEP_SOURCE_DIR_${_dep_key}" "${_dep_source_dir}")
            set(${_dep_name}_SOURCE_DIR "${_dep_source_dir}" PARENT_SCOPE)
            message(STATUS "[deps ${_step}/${_deps_len}] Ready '${_dep_name}' (${_dep_source_dir})")
        endif()
    endforeach()
endfunction()
