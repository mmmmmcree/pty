include_guard(DIRECTORY)

# Automated test suites; loaded only when BUILD_TESTS is enabled.
option(${lib_option_prefix}_BUILD_VERIFY "Register ${lib_name} GoogleTest verification target" ON)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/benchmark/CMakeLists.txt")
    include("${lib_root}/cmake/utilities/dependencies/deps_manifest.cmake")
    lcf_deps_manifest_is_satisfied("${CMAKE_CURRENT_LIST_DIR}/benchmark/deps.json" _lcf_benchmark_deps_ready)
    option(${lib_option_prefix}_BUILD_BENCHMARKS
        "Build ${lib_name} Google Benchmark programs (fetches tests/benchmark/deps.json when enabled)"
        ${_lcf_benchmark_deps_ready})
endif()
