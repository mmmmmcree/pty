include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/executable_target.cmake")

# Common compile settings for automated test programs, independent of library identity.
function(lcf_test_target target)
    lcf_executable_target(${target} ${ARGN})
    target_include_directories(${target} PRIVATE "${lib_test_include_dir}")
    target_compile_definitions(${target} PRIVATE
        LCF_TEST_USE_MODULES=$<BOOL:${${lib_option_prefix}_USE_MODULES}>)
endfunction()
