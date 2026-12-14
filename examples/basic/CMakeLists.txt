set(basic_target ${lib_example_target_prefix}_basic)
add_executable(${basic_target} ${lib_example_exclude_from_all} basic_main.cpp)
lcf_executable_target(${basic_target})
