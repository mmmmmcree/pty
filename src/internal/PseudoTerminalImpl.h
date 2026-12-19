#pragma once

#include <pty/PseudoTerminal.h>
#include <pty/utils/enum_flags.h>
#include <pty/utils/handle/SharedHandle.h>

#include "internal/ByteRing.h"
#include "platform/PseudoTerminalBackend.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace lcf::pty::details {

inline constexpr PseudoTerminalFlags k_all_pseudo_terminal_flags = PseudoTerminalFlags::eNoTerminateOnClose;
inline constexpr SpawnFlags k_all_spawn_flags = SpawnFlags::eClearEnvironment;

constexpr bool has_valid_options(const PseudoTerminalOptions & options) noexcept
{
    constexpr std::size_t k_max_buffer_bytes = std::numeric_limits<std::uint32_t>::max();
    return options.getOutputBufferBytes() > 0u
        and options.getOutputBufferBytes() <= k_max_buffer_bytes
        and options.getInitialSize().isValid()
        and utils::has_flags(k_all_pseudo_terminal_flags, options.getFlags());
}

constexpr bool has_valid_spawn_options(const SpawnOptions & options) noexcept
{
    if (options.getProgram().empty()) { return false; }
    if (options.getSize().has_value() and not options.getSize()->isValid()) { return false; }
    return utils::has_flags(k_all_spawn_flags, options.getFlags());
}

template <typename Callback>
struct CallbackBox
{
    explicit CallbackBox(Callback callback) noexcept(std::is_nothrow_move_constructible_v<Callback>) :
        m_callback(std::move(callback)) {}

    void retain() noexcept { m_ref_count.fetch_add(1u, std::memory_order_relaxed); }
    void release() noexcept
    {
        if (m_ref_count.fetch_sub(1u, std::memory_order_acq_rel) == 1u) { delete this; }
    }

    std::atomic<std::size_t> m_ref_count {1u};
    Callback m_callback;
};

struct PseudoTerminalImpl
{
    static constexpr std::size_t k_wake_target_count = 2u;
    using clock_t = PseudoTerminal::clock_t;
    using output_callback_t = PseudoTerminal::output_callback_t;
    using exit_callback_t = PseudoTerminal::exit_callback_t;
    using output_callback_box_t = CallbackBox<output_callback_t>;
    using exit_callback_box_t = CallbackBox<exit_callback_t>;
public:
    PseudoTerminalImpl(std::pmr::memory_resource & resource, const PseudoTerminalOptions & options);
    PseudoTerminalImpl(const PseudoTerminalImpl &) = delete;
    PseudoTerminalImpl & operator=(const PseudoTerminalImpl &) = delete;
    ~PseudoTerminalImpl() noexcept { this->close(); }
public:
    std::pmr::memory_resource & getMemoryResource() const noexcept { return m_resource; }
    std::error_code spawn(const SpawnOptions & options) noexcept;
    void close() noexcept;
    std::error_code write(std::string_view utf8_bytes) noexcept;
    std::error_code writeLine(std::string_view utf8_line) noexcept;
    std::error_code sendSignal(ControlSignal signal) noexcept;
    std::error_code resize(TerminalSize size) noexcept;
    std::size_t readOutput(std::span<char> dest) noexcept;
    bool drainReadyIo() noexcept;
    std::error_code wait() noexcept;
    std::error_code waitUntil(clock_t::time_point deadline) noexcept;
    bool canWait() const noexcept;
    void wake() noexcept;
    void requestStop() noexcept;
    void clearStopRequest() noexcept { m_stop_requested.store(false, std::memory_order_release); }
    bool isStopRequested() const noexcept { return m_stop_requested.load(std::memory_order_acquire); }
    PseudoTerminalFlags getFlags() const noexcept { return static_cast<PseudoTerminalFlags>(m_flags.load(std::memory_order_acquire)); }
    void addFlags(PseudoTerminalFlags flags) noexcept { m_flags.fetch_or(std::to_underlying(flags), std::memory_order_acq_rel); }
    void removeFlags(PseudoTerminalFlags flags) noexcept { m_flags.fetch_and(static_cast<std::uint8_t>(~std::to_underlying(flags)), std::memory_order_acq_rel); }
    void setWakeTarget(WakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept;
    void setOutputCallback(output_callback_t callback) noexcept;
    void setExitCallback(exit_callback_t callback) noexcept;
    PseudoTerminalSnapshot getSnapshot() const noexcept;
private:
    bool isRunning() const noexcept;
    bool hasPendingWake() const noexcept;
    void resetAndAcknowledgeWake() noexcept;
    template <WakeTargetKind wake_target_kind>
    void notifyWakeTarget() const noexcept;
    std::size_t availableOutputCapacity() const noexcept;
    bool canAcceptOutput() const noexcept { return this->availableOutputCapacity() > 0u; }
    std::size_t handleOutputChunk(std::string_view chunk) noexcept;
    void handleExit(ExitStatus status) noexcept;
    std::error_code waitImpl(std::optional<clock_t::time_point> deadline) noexcept;
private:
    std::pmr::memory_resource & m_resource;
    mutable std::mutex m_control_mutex {};
    mutable std::shared_mutex m_state_mutex {};
    mutable std::mutex m_callback_mutex {};
    ByteRing m_output_ring;
    PseudoTerminalBackend m_backend {};
    TerminalSize m_default_size {};
    TerminalSize m_size {};
    PseudoTerminalState m_state = PseudoTerminalState::eIdle;
    std::uint64_t m_process_id = 0;
    std::optional<ExitStatus> m_exit_status {};
    bool m_eof = false;
    std::atomic<std::uint64_t> m_total_bytes_read {0};
    std::atomic<std::uint64_t> m_total_bytes_written {0};
    std::atomic<std::uint8_t> m_flags {std::to_underlying(config::k_default_pseudo_terminal_flags)};
    std::atomic<std::uint64_t> m_wake_gen {0u};
    std::atomic<std::uint64_t> m_acked_wake_gen {0u};
    std::atomic<bool> m_stop_requested {false};
    std::atomic<bool> m_has_output_callback {false};
    std::array<utils::AnyWakeableRef, k_wake_target_count> m_wake_targets {};
    utils::SharedHandle<output_callback_box_t *> m_output_callback_sh {};
    utils::SharedHandle<exit_callback_box_t *> m_exit_callback_sh {};
};

} // namespace lcf::pty::details
