#pragma once

#include <pty/config/macros.h>
#include <pty/export.h>

#include <system_error>
#include <type_traits>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty {

enum class errc : int
{
    ok = 0,
    invalid_argument,
    already_running,
    not_running,
    spawn_failed,
    io_read_failed,
    io_write_failed,
    resize_failed,
    signal_failed,
    allocation_failed,
    unsupported,
};

LCF_PTY_API const std::error_category & error_category() noexcept;

inline std::error_code make_error_code(errc code) noexcept { return {std::to_underlying(code), error_category()}; }

} // namespace lcf::pty

template <>
struct std::is_error_code_enum<lcf::pty::errc> : std::true_type {};
