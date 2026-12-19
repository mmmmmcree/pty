#pragma once

#include <pty/config/macros.h>
#include <pty/utils/enum_flags.h>

#include <concepts>
#include <cstdint>

LCF_PTY_EXPORT
namespace lcf::pty {

enum class PseudoTerminalFlags : std::uint8_t
{
    eNone = 0x0u,
    eNoTerminateOnClose = 0x1u << 0,
};

enum class SpawnFlags : std::uint8_t
{
    eNone = 0x0u,
    eClearEnvironment = 0x1u << 0,
};

enum class WakeTargetKind : std::uint8_t
{
    eOutput = 0,
    eExit = 1,
};

enum class PseudoTerminalState : std::uint8_t
{
    eIdle = 0,
    eRunning,
    eExited,
};

enum class ControlSignal : std::uint8_t
{
    eInterrupt = 0,
    eEof,
    eSuspend,
    eTerminate,
    eKill,
};

template <typename Enum>
concept pty_enum_flags_c = std::same_as<Enum, PseudoTerminalFlags> or std::same_as<Enum, SpawnFlags>;

} // namespace lcf::pty

LCF_PTY_EXPORT
namespace lcf::pty::utils {

template <pty_enum_flags_c Enum>
inline constexpr bool is_enum_flags_v<Enum> = true;

} // namespace lcf::pty::utils

LCF_PTY_EXPORT
namespace lcf::pty {

template <pty_enum_flags_c Enum> constexpr Enum operator|(Enum lhs, Enum rhs) noexcept { return utils::bit_or(lhs, rhs); }
template <pty_enum_flags_c Enum> constexpr Enum operator&(Enum lhs, Enum rhs) noexcept { return utils::bit_and(lhs, rhs); }
template <pty_enum_flags_c Enum> constexpr Enum operator^(Enum lhs, Enum rhs) noexcept { return utils::bit_xor(lhs, rhs); }
template <pty_enum_flags_c Enum> constexpr Enum operator~(Enum value) noexcept { return utils::bit_not(value); }
template <pty_enum_flags_c Enum> constexpr Enum & operator|=(Enum & lhs, Enum rhs) noexcept { return lhs = utils::bit_or(lhs, rhs); }
template <pty_enum_flags_c Enum> constexpr Enum & operator&=(Enum & lhs, Enum rhs) noexcept { return lhs = utils::bit_and(lhs, rhs); }
template <pty_enum_flags_c Enum> constexpr Enum & operator^=(Enum & lhs, Enum rhs) noexcept { return lhs = utils::bit_xor(lhs, rhs); }

} // namespace lcf::pty
