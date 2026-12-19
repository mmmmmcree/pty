#pragma once

#include <pty/config/macros.h>
#include <pty/declarations/enums.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

LCF_PTY_EXPORT
namespace lcf::pty {

struct TerminalSize
{
    constexpr std::uint16_t getCols() const noexcept { return m_cols; }
    constexpr std::uint16_t getRows() const noexcept { return m_rows; }
    constexpr bool isEmpty() const noexcept { return m_cols == 0u or m_rows == 0u; }
    constexpr bool isValid() const noexcept { return not this->isEmpty(); }
    constexpr bool operator==(const TerminalSize &) const noexcept = default;

    std::uint16_t m_cols = 0u;
    std::uint16_t m_rows = 0u;
};

struct ExitStatus
{
    constexpr std::int32_t getCode() const noexcept { return m_code; }
    constexpr std::int32_t getSignal() const noexcept { return m_signal; }
    constexpr bool exitedNormally() const noexcept { return m_signal == 0; }
    constexpr bool operator==(const ExitStatus &) const noexcept = default;

    std::int32_t m_code = 0;
    std::int32_t m_signal = 0;
};

struct EnvironmentEntry
{
    constexpr std::string_view getName() const noexcept { return m_name; }
    constexpr std::optional<std::string_view> getValue() const noexcept
    {
        if (m_value.has_value()) { return std::string_view {*m_value}; }
        return std::nullopt;
    }
    constexpr bool isUnset() const noexcept { return not m_value.has_value(); }
    constexpr bool operator==(const EnvironmentEntry &) const noexcept = default;

    std::string m_name {};
    std::optional<std::string> m_value {};
};

struct PseudoTerminalSnapshot
{
    constexpr PseudoTerminalState getState() const noexcept { return m_state; }
    constexpr bool isRunning() const noexcept { return m_state == PseudoTerminalState::eRunning; }
    constexpr bool hasExited() const noexcept { return m_state == PseudoTerminalState::eExited; }
    constexpr std::uint64_t getProcessId() const noexcept { return m_process_id; }
    constexpr TerminalSize getSize() const noexcept { return m_size; }
    constexpr std::size_t getBufferedOutputBytes() const noexcept { return m_buffered_output_bytes; }
    constexpr std::uint64_t getTotalBytesRead() const noexcept { return m_total_bytes_read; }
    constexpr std::uint64_t getTotalBytesWritten() const noexcept { return m_total_bytes_written; }
    constexpr std::optional<ExitStatus> getExitStatus() const noexcept { return m_exit_status; }
    constexpr PseudoTerminalFlags getFlags() const noexcept { return m_flags; }
    constexpr bool isEof() const noexcept { return m_eof; }
    constexpr bool isStopRequested() const noexcept { return m_stop_requested; }
    constexpr bool operator==(const PseudoTerminalSnapshot &) const noexcept = default;

    PseudoTerminalState m_state = PseudoTerminalState::eIdle;
    std::uint64_t m_process_id = 0;
    TerminalSize m_size {};
    std::size_t m_buffered_output_bytes = 0;
    std::uint64_t m_total_bytes_read = 0;
    std::uint64_t m_total_bytes_written = 0;
    std::optional<ExitStatus> m_exit_status {};
    PseudoTerminalFlags m_flags = PseudoTerminalFlags::eNone;
    bool m_eof = false;
    bool m_stop_requested = false;
};

struct StorageRequirements
{
    constexpr StorageRequirements & operator+=(StorageRequirements right) noexcept
    {
        if (right.m_size_bytes == 0u) { return *this; }
        constexpr std::size_t k_max_size = std::numeric_limits<std::size_t>::max();
        const std::size_t alignment = std::max<std::size_t>(right.m_alignment, 1u);
        const std::size_t padding = (alignment - m_size_bytes % alignment) % alignment;
        const std::size_t available = k_max_size - m_size_bytes;
        if (padding > available or right.m_size_bytes > available - padding) { m_size_bytes = k_max_size; }
        else { m_size_bytes += padding + right.m_size_bytes; }
        m_alignment = std::max(m_alignment, alignment);
        return *this;
    }
    constexpr std::size_t getSizeBytes() const noexcept { return m_size_bytes; }
    constexpr std::size_t getAlignment() const noexcept { return m_alignment; }
    constexpr bool isEmpty() const noexcept { return m_size_bytes == 0u; }
    constexpr bool operator==(const StorageRequirements &) const noexcept = default;
    friend constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept
    { return left += right; }

    std::size_t m_size_bytes = 0;
    std::size_t m_alignment = 1;
};

} // namespace lcf::pty
