#pragma once

#include <pty/config/macros.h>

#include <concepts>

LCF_PTY_EXPORT
namespace lcf::pty {

template <typename T>
concept wakeable_c = requires(T & target) {
    { target.wake() } noexcept -> std::same_as<void>;
};

} // namespace lcf::pty
