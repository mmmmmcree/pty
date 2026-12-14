#pragma once

#include <pty/config/macros.h>
#include <pty/utils/enum_flags.h>

#include <cstdint>

LCF_PTY_EXPORT
namespace lcf::pty {

enum class PseudoTerminalFlags : std::uint8_t
{
    eNone = 0x0u,
    eNoTerminateOnClose = 0x1u << 0,
};

template <>
inline constexpr bool is_enum_flags_v<PseudoTerminalFlags> = true;

enum class SpawnFlags : std::uint8_t
{
    eNone = 0x0u,
    eClearEnvironment = 0x1u << 0,
};

template <>
inline constexpr bool is_enum_flags_v<SpawnFlags> = true;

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

} // namespace lcf::pty
