# Library-private platform sources and compilation settings; keep OS headers strictly out of public headers.
block(PROPAGATE lib_package_dependencies)
    if(WIN32)
        set(_platform_dir "${lib_root}/src/platform/win32")
        target_compile_definitions(${lib_target} PRIVATE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
            UNICODE
            _UNICODE
            _WIN32_WINNT=0x0A00
            NTDDI_VERSION=0x0A000006
        )
    elseif(UNIX)
        set(_platform_dir "${lib_root}/src/platform/posix")
        include(CheckCXXSourceCompiles)
        check_cxx_source_compiles([[
            #include <sys/eventfd.h>
            int main() { return ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); }
        ]] LCF_PTY_HAS_EVENTFD)
        if(LCF_PTY_HAS_EVENTFD)
            target_compile_definitions(${lib_target} PRIVATE LCF_PTY_HAS_EVENTFD)
        endif()
        find_package(Threads REQUIRED)
        target_link_libraries(${lib_target} PRIVATE Threads::Threads)
        string(APPEND lib_package_dependencies "find_dependency(Threads)\n")
    else()
        message(FATAL_ERROR "Unsupported platform for lcf::pty.")
    endif()

    file(GLOB _platform_sources CONFIGURE_DEPENDS "${_platform_dir}/*.cpp")
    target_sources(${lib_target} PRIVATE ${_platform_sources})
    target_include_directories(${lib_target} PRIVATE "${_platform_dir}")
endblock()
