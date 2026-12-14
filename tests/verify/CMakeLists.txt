include("${lib_root}/cmake/utilities/dependencies/deps_manifest.cmake")

set(verify_target ${lib_target}_verify)

get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
set(_build_config_args)
set(_ctest_config_args)
if(_is_multi_config)
    set(_build_config_args --config "$<CONFIG>")
    set(_ctest_config_args -C "$<CONFIG>")
endif()

lcf_deps_manifest_is_satisfied("${CMAKE_CURRENT_LIST_DIR}/deps.json" _verify_deps_ready)
if(NOT _verify_deps_ready AND NOT ${lib_option_prefix}_IN_MAIN_BUILD)
    lcf_read_deps_packages("${CMAKE_CURRENT_LIST_DIR}/deps.json" _verify_packages)
    include("${lib_root}/cmake/utilities/dependencies/deferred_subbuild.cmake")
    lcf_defer_subbuild(
        TARGET ${verify_target}
        SUB_OPTIONS
            -D${lib_option_prefix}_BUILD_TESTS:BOOL=ON
            -D${lib_option_prefix}_BUILD_VERIFY:BOOL=ON
        PACKAGES ${_verify_packages}
        FORWARD_TARGETS ${verify_target}_run
    )
    add_test(NAME ${lib_target}.verify
        COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
            ${_build_config_args} --target ${verify_target}_run)
    set_tests_properties(${lib_target}.verify PROPERTIES
        LABELS verify RUN_SERIAL TRUE)
    return()
endif()

lcf_fetch_deps_manifest("${CMAKE_CURRENT_LIST_DIR}/deps.json")

add_executable(${verify_target} headers_test.cpp)
lcf_test_target(${verify_target} GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(${verify_target}
    TEST_PREFIX ${lib_target}.verify.
    DISCOVERY_MODE PRE_TEST
    PROPERTIES LABELS verify TIMEOUT 30)

add_custom_target(${verify_target}_run
    COMMAND "${CMAKE_CTEST_COMMAND}"
        --test-dir "${CMAKE_CURRENT_BINARY_DIR}" ${_ctest_config_args}
        --output-on-failure --no-tests=error
    DEPENDS ${verify_target}
    USES_TERMINAL VERBATIM)
