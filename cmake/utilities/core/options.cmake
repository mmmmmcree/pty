# Project options
option(${lib_option_prefix}_INSTALL "Install ${lib_name} and its CMake package" ${PROJECT_IS_TOP_LEVEL})
if(lib_module_files)
    option(${lib_option_prefix}_USE_MODULES "Build the ${lib_name} named module" OFF)
else()
    set(${lib_option_prefix}_USE_MODULES OFF)
endif()

# Development entry points; optional targets are built on demand (EXCLUDE_FROM_ALL).
if(EXISTS "${lib_root}/tests/CMakeLists.txt")
    option(${lib_option_prefix}_BUILD_TESTS "Register ${lib_name} test targets" ${PROJECT_IS_TOP_LEVEL})
endif()
if(EXISTS "${lib_root}/examples/CMakeLists.txt")
    option(${lib_option_prefix}_BUILD_EXAMPLES "Register ${lib_name} example targets" ${PROJECT_IS_TOP_LEVEL})
endif()
if(EXISTS "${lib_root}/sandbox/CMakeLists.txt")
    option(${lib_option_prefix}_BUILD_SANDBOX "Register the ${lib_name} sandbox target" ${PROJECT_IS_TOP_LEVEL})
endif()

# Internal switch (also available to parent projects whose targets cannot cross a nested build boundary).
option(${lib_option_prefix}_IN_MAIN_BUILD "Build deferred test sub-builds directly in this CMake tree" OFF)
mark_as_advanced(${lib_option_prefix}_IN_MAIN_BUILD)
