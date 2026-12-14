cmake_minimum_required(VERSION 3.28)

# Clear per-library config variables so nested lcf_cpp_libs subprojects never inherit parent settings.
foreach(_var IN ITEMS lib_name lib_package lib_version lib_cxx_standard lib_header_only
                      lib_namespace lib_option_prefix lib_headers lib_sources
                      lib_source_exclude_regex lib_module_files lib_module_name
                      lib_test_header lib_apple_languages)
    unset(${_var})
endforeach()

include(cmake/project/config.cmake)
project(${lib_package} VERSION ${lib_version} LANGUAGES CXX)
if(APPLE AND lib_apple_languages)
    enable_language(${lib_apple_languages})
endif()
include(cmake/utilities/core/library.cmake)

if(EXISTS "${lib_root}/cmake/project/configure.cmake")
    include(cmake/project/configure.cmake)
endif()

if(${lib_option_prefix}_BUILD_TESTS AND EXISTS "${lib_root}/tests/CMakeLists.txt")
    enable_testing()
    add_subdirectory(tests)
endif()

if(${lib_option_prefix}_BUILD_EXAMPLES AND EXISTS "${lib_root}/examples/CMakeLists.txt")
    add_subdirectory(examples)
endif()

if(${lib_option_prefix}_BUILD_SANDBOX AND EXISTS "${lib_root}/sandbox/CMakeLists.txt")
    add_subdirectory(sandbox)
endif()

if(${lib_option_prefix}_INSTALL)
    include(cmake/utilities/packaging/install.cmake)
endif()
