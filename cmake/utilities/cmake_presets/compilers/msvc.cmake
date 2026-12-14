lcf_cmake_preset_compiler(msvc
    DISPLAY_NAME "MSVC"
    DESCRIPTION "Visual C++ (cl, x64)"
    GENERATOR "Ninja Multi-Config"
    C_COMPILER cl
    CXX_COMPILER cl
    HOST_SYSTEM Windows
    ARCHITECTURE x64
    ARCHITECTURE_STRATEGY external
    SUPPORTS_MODULES
    CONFIGURATIONS Debug Release RelWithDebInfo MinSizeRel
)
