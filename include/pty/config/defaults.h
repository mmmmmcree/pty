#pragma once

#include <pty/config/macros.h>
#include <pty/declarations/enums.h>

#include <cstddef>
#include <cstdint>

LCF_PTY_EXPORT
namespace lcf::pty::config {

inline constexpr std::size_t k_default_output_buffer_bytes = 256u * 1024u;
inline constexpr std::uint16_t k_default_cols = 80u;
inline constexpr std::uint16_t k_default_rows = 24u;
inline constexpr PseudoTerminalFlags k_default_pseudo_terminal_flags = PseudoTerminalFlags::eNone;
inline constexpr SpawnFlags k_default_spawn_flags = SpawnFlags::eNone;

} // namespace lcf::pty::config
