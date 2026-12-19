#pragma once

#include "NativePseudoTerminal.h"
#include "platform/pty_common.h"

#include <pty/declarations/enums.h>
#include <pty/declarations/structs.h>
#include <pty/options.h>

#include <chrono>
#include <cstddef>
#include <expected>
#include <mutex>
#include <optional>
#include <string_view>
#include <system_error>

namespace lcf::pty::details {

void configure_shell_command(SpawnOptions & options, std::string_view command_line);

class PseudoTerminalBackend
{
public:
    using clock_t = std::chrono::steady_clock;
public:
    PseudoTerminalBackend() noexcept;
    ~PseudoTerminalBackend() noexcept;
    PseudoTerminalBackend(const PseudoTerminalBackend &) = delete;
    PseudoTerminalBackend & operator=(const PseudoTerminalBackend &) = delete;
public:
    std::expected<SpawnResult, std::error_code> spawn(const SpawnOptions & options, TerminalSize initial_size, std::mutex & control_mutex) noexcept;
    void close(PseudoTerminalFlags flags, std::mutex & control_mutex) noexcept;
    std::error_code write(std::string_view utf8_bytes) noexcept;
    std::error_code resize(TerminalSize size) noexcept;
    std::error_code sendSignal(ControlSignal signal) noexcept;
    bool readReadyIo(const PtyCallbacks & callbacks, std::size_t max_output_bytes, std::mutex & control_mutex, bool & reached_eof) noexcept;
    bool hasPendingIo(bool can_accept_output) const noexcept;
    std::expected<bool, std::error_code> wait(std::optional<clock_t::time_point> deadline, bool can_accept_output) const noexcept;
    void signalWake() const noexcept;
    void resetWake() const noexcept;
private:
    NativePseudoTerminal m_native {};
};

} // namespace lcf::pty::details
