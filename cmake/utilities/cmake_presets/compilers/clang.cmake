lcf_cmake_preset_compiler(clang
    DISPLAY_NAME "Clang"
    DESCRIPTION "LLVM Clang (clang++)"
    GENERATOR "Ninja Multi-Config"
    C_COMPILER clang
    CXX_COMPILER clang++
    SUPPORTS_MODULES
    MODULES_EXCLUDE_HOST_SYSTEM Darwin
    CONFIGURATIONS Debug Release RelWithDebInfo MinSizeRel
)
