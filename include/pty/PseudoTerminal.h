#pragma once

#include <pty/config/macros.h>
#include <pty/declarations/enums.h>
#include <pty/declarations/structs.h>
#include <pty/export.h>
#include <pty/options.h>
#include <pty/utils/AnyWakeableRef.h>
#include <pty/utils/handle/UniqueHandle.h>

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty::details {

struct PseudoTerminalImpl;

} // namespace lcf::pty::details

LCF_PTY_EXPORT
namespace lcf::pty::utils {

template <>
struct unique_handle_traits<pty::details::PseudoTerminalImpl *>
{
    LCF_PTY_API static void destroy(pty::details::PseudoTerminalImpl * impl_p) noexcept;
};

} // namespace lcf::pty::utils

LCF_PTY_EXPORT
namespace lcf::pty {

class PseudoTerminal;

[[nodiscard]] LCF_PTY_API std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(const PseudoTerminalOptions & options = {}) noexcept;
[[nodiscard]] LCF_PTY_API std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(
    const SpawnOptions & spawn_options, const PseudoTerminalOptions & options = {}) noexcept;

class PseudoTerminal
{
    friend LCF_PTY_API std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(const PseudoTerminalOptions &) noexcept;
public:
    using clock_t = std::chrono::steady_clock;
    using output_callback_t = std::function<void(std::string_view)>;
    using exit_callback_t = std::function<void(ExitStatus)>;
public:
    ~PseudoTerminal() noexcept = default;
    PseudoTerminal() noexcept = default;
    PseudoTerminal(const PseudoTerminal &) = delete;
    PseudoTerminal(PseudoTerminal &&) noexcept = default;
    PseudoTerminal & operator=(const PseudoTerminal &) = delete;
    PseudoTerminal & operator=(PseudoTerminal &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_uh); }
public:
    LCF_PTY_API std::error_code spawn(const SpawnOptions & options) noexcept;
    LCF_PTY_API void close() noexcept;
    LCF_PTY_API std::error_code write(std::string_view utf8_bytes) noexcept;
    LCF_PTY_API std::error_code writeLine(std::string_view utf8_line) noexcept;
    LCF_PTY_API std::error_code sendSignal(ControlSignal signal) noexcept;
    LCF_PTY_API std::error_code resize(TerminalSize size) noexcept;
    LCF_PTY_API std::size_t readOutput(std::span<char> dest) noexcept;
    LCF_PTY_API bool drainReadyIo() noexcept;
    LCF_PTY_API std::error_code wait() noexcept;
    LCF_PTY_API std::error_code waitUntil(clock_t::time_point deadline) noexcept;
    LCF_PTY_API bool canWait() const noexcept;
    LCF_PTY_API void wake() noexcept;
    LCF_PTY_API void requestStop() noexcept;
    LCF_PTY_API void clearStopRequest() noexcept;
    LCF_PTY_API bool isStopRequested() const noexcept;
    LCF_PTY_API PseudoTerminalFlags getFlags() const noexcept;
    LCF_PTY_API void addFlags(PseudoTerminalFlags flags) noexcept;
    LCF_PTY_API void removeFlags(PseudoTerminalFlags flags) noexcept;
    LCF_PTY_API void setWakeTarget(WakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept;
    LCF_PTY_API void setOutputCallback(output_callback_t callback) noexcept;
    LCF_PTY_API void setExitCallback(exit_callback_t callback) noexcept;
    LCF_PTY_API PseudoTerminalSnapshot getSnapshot() const noexcept;
private:
    explicit PseudoTerminal(utils::UniqueHandle<details::PseudoTerminalImpl *> impl_uh) noexcept : m_impl_uh(std::move(impl_uh)) {}
private:
    utils::UniqueHandle<details::PseudoTerminalImpl *> m_impl_uh {};
};

} // namespace lcf::pty
