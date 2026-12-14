include(options.cmake)
include("${lib_root}/cmake/utilities/targets/test_target.cmake")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/common")
configure_file(common/library_under_test.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/common/library_under_test.h" @ONLY)
set(lib_test_include_dir "${CMAKE_CURRENT_BINARY_DIR}/common")

if(${lib_option_prefix}_BUILD_VERIFY)
    add_subdirectory(verify)
endif()

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/benchmark/CMakeLists.txt")
    if(${lib_option_prefix}_BUILD_BENCHMARKS)
        add_subdirectory(benchmark)
    else()
        message(STATUS "[tests] Opt-in benchmark disabled (enable ${lib_option_prefix}_BUILD_BENCHMARKS in CMake Cache to fetch deps and register EXECUTABLE)")
    endif()
endif()
