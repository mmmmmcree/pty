#include <pty/PseudoTerminal.h>
#include <pty/error.h>
#include <pty/utils/enum_flags.h>
#include <pty/utils/storage.h>

#include "internal/ByteRing.h"
#include "platform/PseudoTerminalBackend.h"

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <limits>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

namespace lcf::pty::details {

struct PseudoTerminalImpl
{
    static constexpr std::size_t k_wake_target_count = 2u;
    using clock_t = PseudoTerminal::clock_t;
    using output_callback_t = PseudoTerminal::output_callback_t;
    using exit_callback_t = PseudoTerminal::exit_callback_t;
public:
    PseudoTerminalImpl(std::pmr::memory_resource & resource, const PseudoTerminalOptions & options);
    PseudoTerminalImpl(const PseudoTerminalImpl &) = delete;
    PseudoTerminalImpl & operator=(const PseudoTerminalImpl &) = delete;
    ~PseudoTerminalImpl() noexcept { this->close(); }
public:
    std::pmr::memory_resource & getMemoryResource() const noexcept { return m_resource; }
    std::error_code spawn(const SpawnOptions & options) noexcept;
    void close() noexcept;
    bool isRunning() const noexcept;
    std::optional<ExitStatus> tryGetExitStatus() const noexcept;
    std::uint64_t getProcessId() const noexcept;
    std::error_code write(std::string_view utf8_bytes) noexcept;
    std::error_code writeLine(std::string_view utf8_line) noexcept;
    std::error_code sendSignal(ControlSignal signal) noexcept;
    std::error_code resize(TerminalSize size) noexcept;
    TerminalSize getSize() const noexcept;
    std::size_t readOutput(std::span<char> dest) noexcept;
    std::size_t getBufferedOutputBytes() const noexcept;
    bool drainReadyIo() noexcept;
    std::error_code wait() noexcept;
    std::error_code waitUntil(clock_t::time_point deadline) noexcept;
    bool canWait() const noexcept;
    void wake() noexcept;
    void requestStop() noexcept;
    void clearStopRequest() noexcept { m_stop_requested.store(false, std::memory_order_release); }
    bool isStopRequested() const noexcept { return m_stop_requested.load(std::memory_order_acquire); }
    PseudoTerminalFlags getFlags() const noexcept
    { return static_cast<PseudoTerminalFlags>(m_flags.load(std::memory_order_acquire)); }
    void addFlags(PseudoTerminalFlags flags) noexcept
    { m_flags.fetch_or(std::to_underlying(flags), std::memory_order_acq_rel); }
    void removeFlags(PseudoTerminalFlags flags) noexcept
    { m_flags.fetch_and(static_cast<std::uint8_t>(~std::to_underlying(flags)), std::memory_order_acq_rel); }
    void setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept;
    void setOutputCallback(output_callback_t callback) noexcept;
    void setExitCallback(exit_callback_t callback) noexcept;
    PseudoTerminalSnapshot getSnapshot() const noexcept;
private:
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
    std::atomic<bool> m_wake_pending {false};
    std::atomic<bool> m_stop_requested {false};
    std::atomic<bool> m_has_output_callback {false};
    std::array<AnyWakeableRef, k_wake_target_count> m_wake_targets {};
    output_callback_t m_output_callback {};
    exit_callback_t m_exit_callback {};
};

namespace {

constexpr PseudoTerminalFlags k_all_pseudo_terminal_flags = PseudoTerminalFlags::eNoTerminateOnClose;
constexpr SpawnFlags k_all_spawn_flags = SpawnFlags::eClearEnvironment;

constexpr bool has_valid_options(const PseudoTerminalOptions & options) noexcept
{
    return options.getOutputBufferBytes() > 0u and options.getOutputBufferBytes() <= UINT32_MAX and
        options.getInitialSize().isValid() and has_flags(k_all_pseudo_terminal_flags, options.getFlags());
}

bool has_valid_spawn_options(const SpawnOptions & options) noexcept
{
    if (options.getProgram().empty()) { return false; }
    if (options.getSize().has_value() and not options.getSize()->isValid()) { return false; }
    return has_flags(k_all_spawn_flags, options.getFlags());
}

} // namespace

} // namespace lcf::pty::details

namespace lcf::pty {

namespace details {

void PseudoTerminalImplHandleTraits::close(PseudoTerminalImpl * impl_p) noexcept
{
    std::pmr::polymorphic_allocator<PseudoTerminalImpl> allocator {std::addressof(impl_p->getMemoryResource())};
    allocator.delete_object(impl_p);
}

} // namespace details

details::PseudoTerminalImpl & PseudoTerminal::getImpl() const noexcept
{
    assert(m_impl.isValid());
    return *m_impl;
}

std::error_code PseudoTerminal::spawn(const SpawnOptions & options) noexcept { return this->getImpl().spawn(options); }
void PseudoTerminal::close() noexcept { this->getImpl().close(); }
bool PseudoTerminal::isRunning() const noexcept { return this->getImpl().isRunning(); }
std::optional<ExitStatus> PseudoTerminal::tryGetExitStatus() const noexcept { return this->getImpl().tryGetExitStatus(); }
std::uint64_t PseudoTerminal::getProcessId() const noexcept { return this->getImpl().getProcessId(); }
std::error_code PseudoTerminal::write(std::string_view utf8_bytes) noexcept { return this->getImpl().write(utf8_bytes); }
std::error_code PseudoTerminal::writeLine(std::string_view utf8_line) noexcept { return this->getImpl().writeLine(utf8_line); }
std::error_code PseudoTerminal::sendSignal(ControlSignal signal) noexcept { return this->getImpl().sendSignal(signal); }
std::error_code PseudoTerminal::resize(TerminalSize size) noexcept { return this->getImpl().resize(size); }
TerminalSize PseudoTerminal::getSize() const noexcept { return this->getImpl().getSize(); }
std::size_t PseudoTerminal::readOutput(std::span<char> dest) noexcept { return this->getImpl().readOutput(dest); }
std::size_t PseudoTerminal::getBufferedOutputBytes() const noexcept { return this->getImpl().getBufferedOutputBytes(); }
bool PseudoTerminal::drainReadyIo() noexcept { return this->getImpl().drainReadyIo(); }
std::error_code PseudoTerminal::wait() noexcept { return this->getImpl().wait(); }
std::error_code PseudoTerminal::waitUntil(clock_t::time_point deadline) noexcept { return this->getImpl().waitUntil(deadline); }
bool PseudoTerminal::canWait() const noexcept { return this->getImpl().canWait(); }
void PseudoTerminal::wake() noexcept { this->getImpl().wake(); }
void PseudoTerminal::requestStop() noexcept { this->getImpl().requestStop(); }
void PseudoTerminal::clearStopRequest() noexcept { this->getImpl().clearStopRequest(); }
bool PseudoTerminal::isStopRequested() const noexcept { return this->getImpl().isStopRequested(); }
PseudoTerminalFlags PseudoTerminal::getFlags() const noexcept { return this->getImpl().getFlags(); }
void PseudoTerminal::addFlags(PseudoTerminalFlags flags) noexcept { this->getImpl().addFlags(flags); }
void PseudoTerminal::removeFlags(PseudoTerminalFlags flags) noexcept { this->getImpl().removeFlags(flags); }
void PseudoTerminal::setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept
{ this->getImpl().setWakeTarget(wake_target_kind, wake_target); }
void PseudoTerminal::setOutputCallback(output_callback_t callback) noexcept
{ this->getImpl().setOutputCallback(std::move(callback)); }
void PseudoTerminal::setExitCallback(exit_callback_t callback) noexcept
{ this->getImpl().setExitCallback(std::move(callback)); }
PseudoTerminalSnapshot PseudoTerminal::getSnapshot() const noexcept { return this->getImpl().getSnapshot(); }

SpawnOptions make_shell_command_options(std::string_view command_line, std::string_view working_directory)
{
    SpawnOptions options {};
#if defined(_WIN32)
    options.setProgram("cmd.exe").addArg("/d").addArg("/s").addArg("/c").addArg(command_line);
#else
    options.setProgram("/bin/sh").addArg("-c").addArg(command_line);
#endif
    if (not working_directory.empty()) { options.setWorkingDirectory(working_directory); }
    return options;
}

std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(const PseudoTerminalOptions & options) noexcept
{
    if (not details::has_valid_options(options)) { return std::unexpected(make_error_code(errc::invalid_argument)); }
    PseudoTerminal terminal;
    auto & resource = options.getMemoryResource();
    try {
        std::pmr::polymorphic_allocator<details::PseudoTerminalImpl> allocator {std::addressof(resource)};
        terminal.m_impl.reset(allocator.new_object<details::PseudoTerminalImpl>(resource, options));
    } catch (const std::exception &) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
    return terminal;
}

std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(
    const SpawnOptions & spawn_options, const PseudoTerminalOptions & options) noexcept
{
    auto expected_terminal = make_pseudo_terminal(options);
    if (not expected_terminal) { return expected_terminal; }
    if (const std::error_code ec = expected_terminal->spawn(spawn_options)) { return std::unexpected(ec); }
    return expected_terminal;
}

template <>
StorageRequirements storage_requirements_of<PseudoTerminal>(const PseudoTerminalOptions & options) noexcept
{
    if (not details::has_valid_options(options)) { return {}; }
    return storage_requirements_of<details::PseudoTerminalImpl>() +
        details::ByteRing::getStorageRequirements(options.getOutputBufferBytes());
}

} // namespace lcf::pty

namespace lcf::pty::details {

PseudoTerminalImpl::PseudoTerminalImpl(std::pmr::memory_resource & resource, const PseudoTerminalOptions & options) :
    m_resource(resource),
    m_output_ring(resource, options.getOutputBufferBytes()),
    m_default_size(options.getInitialSize()),
    m_size(options.getInitialSize()),
    m_flags(std::to_underlying(options.getFlags())),
    m_wake_targets {
        options.getWakeTarget(WakeTargetKind::eOutput),
        options.getWakeTarget(WakeTargetKind::eExit),
    }
{}

std::error_code PseudoTerminalImpl::spawn(const SpawnOptions & options) noexcept
{
    if (not has_valid_spawn_options(options)) { return make_error_code(errc::invalid_argument); }
    {
        std::shared_lock lock {m_state_mutex};
        if (m_state == PseudoTerminalState::eRunning) { return make_error_code(errc::already_running); }
    }

    m_backend.close(this->getFlags(), m_control_mutex);
    const TerminalSize target_size = options.getSize().value_or(m_default_size);
    auto spawned = m_backend.spawn(options, target_size, m_control_mutex);
    if (not spawned) { return spawned.error(); }

    {
        std::scoped_lock lock {m_state_mutex};
        m_output_ring.clear();
        m_state = PseudoTerminalState::eRunning;
        m_process_id = spawned->m_process_id;
        m_size = spawned->m_size;
        m_exit_status.reset();
        m_eof = false;
    }
    m_total_bytes_read.store(0u, std::memory_order_relaxed);
    m_total_bytes_written.store(0u, std::memory_order_relaxed);
    this->wake();
    return {};
}

void PseudoTerminalImpl::close() noexcept
{
    m_backend.close(this->getFlags(), m_control_mutex);
    {
        std::scoped_lock lock {m_state_mutex};
        if (m_state == PseudoTerminalState::eRunning) {
            m_state = PseudoTerminalState::eIdle;
        }
        m_process_id = 0u;
        m_eof = true;
    }
    this->wake();
}

bool PseudoTerminalImpl::isRunning() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return m_state == PseudoTerminalState::eRunning;
}

std::optional<ExitStatus> PseudoTerminalImpl::tryGetExitStatus() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return m_exit_status;
}

std::uint64_t PseudoTerminalImpl::getProcessId() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return m_process_id;
}

std::error_code PseudoTerminalImpl::write(std::string_view utf8_bytes) noexcept
{
    std::scoped_lock lock {m_control_mutex};
    if (utf8_bytes.empty()) {
        return this->isRunning() ? std::error_code {} : make_error_code(errc::not_running);
    }
    const std::error_code ec = m_backend.write(utf8_bytes);
    if (not ec) { m_total_bytes_written.fetch_add(utf8_bytes.size(), std::memory_order_relaxed); }
    return ec;
}

std::error_code PseudoTerminalImpl::writeLine(std::string_view utf8_line) noexcept
{
    std::scoped_lock lock {m_control_mutex};
    if (not utf8_line.empty()) {
        if (const std::error_code ec = m_backend.write(utf8_line)) { return ec; }
        m_total_bytes_written.fetch_add(utf8_line.size(), std::memory_order_relaxed);
    }
    const std::error_code ec = m_backend.write(k_enter_bytes);
    if (not ec) { m_total_bytes_written.fetch_add(k_enter_bytes.size(), std::memory_order_relaxed); }
    return ec;
}

std::error_code PseudoTerminalImpl::sendSignal(ControlSignal signal) noexcept
{
    std::scoped_lock lock {m_control_mutex};
    return m_backend.sendSignal(signal);
}

std::error_code PseudoTerminalImpl::resize(TerminalSize size) noexcept
{
    if (not size.isValid()) { return make_error_code(errc::invalid_argument); }
    {
        std::scoped_lock lock {m_control_mutex};
        if (const std::error_code ec = m_backend.resize(size)) { return ec; }
    }
    std::scoped_lock state_lock {m_state_mutex};
    m_size = size;
    return {};
}

TerminalSize PseudoTerminalImpl::getSize() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return m_size;
}

std::size_t PseudoTerminalImpl::readOutput(std::span<char> dest) noexcept
{
    bool was_full = false;
    std::size_t popped = 0u;
    {
        std::scoped_lock lock {m_state_mutex};
        was_full = m_output_ring.isFull();
        popped = m_output_ring.pop(dest);
    }
    if (was_full and popped > 0u) { this->wake(); }
    return popped;
}

std::size_t PseudoTerminalImpl::getBufferedOutputBytes() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return m_output_ring.size();
}

bool PseudoTerminalImpl::drainReadyIo() noexcept
{
    m_backend.resetWake();
    m_wake_pending.store(false, std::memory_order_release);

    const PtyCallbacks callbacks {
        .m_context_p = this,
        .m_on_output = [](void * context_p, std::string_view chunk) noexcept -> std::size_t {
            return static_cast<PseudoTerminalImpl *>(context_p)->handleOutputChunk(chunk);
        },
        .m_on_exit = [](void * context_p, ExitStatus status) noexcept {
            static_cast<PseudoTerminalImpl *>(context_p)->handleExit(status);
        },
    };

    bool processed = false;
    while (true) {
        const std::size_t max_bytes = this->availableOutputCapacity();
        bool reached_eof = false;
        if (not m_backend.readReadyIo(callbacks, max_bytes, m_control_mutex, reached_eof)) { break; }
        processed = true;
        if (reached_eof) { break; }
    }
    return processed;
}

std::error_code PseudoTerminalImpl::wait() noexcept { return this->waitImpl(std::nullopt); }

std::error_code PseudoTerminalImpl::waitUntil(clock_t::time_point deadline) noexcept
{ return this->waitImpl(deadline); }

bool PseudoTerminalImpl::canWait() const noexcept
{
    return not this->isStopRequested() and
        not m_wake_pending.load(std::memory_order_acquire) and
        not m_backend.hasPendingIo(this->canAcceptOutput());
}

void PseudoTerminalImpl::wake() noexcept
{
    m_wake_pending.store(true, std::memory_order_release);
    m_backend.signalWake();
}

void PseudoTerminalImpl::requestStop() noexcept
{
    m_stop_requested.store(true, std::memory_order_release);
    this->wake();
}

void PseudoTerminalImpl::setWakeTarget(WakeTargetKind wake_target_kind, AnyWakeableRef wake_target) noexcept
{
    const std::size_t index = std::to_underlying(wake_target_kind);
    assert(index < m_wake_targets.size());
    std::scoped_lock lock {m_callback_mutex};
    m_wake_targets[index] = wake_target;
}

void PseudoTerminalImpl::setOutputCallback(output_callback_t callback) noexcept
{
    const bool has_callback = static_cast<bool>(callback);
    {
        std::scoped_lock lock {m_callback_mutex};
        m_output_callback.swap(callback);
    }
    m_has_output_callback.store(has_callback, std::memory_order_release);
    if (has_callback) { this->wake(); }
}

void PseudoTerminalImpl::setExitCallback(exit_callback_t callback) noexcept
{
    std::scoped_lock lock {m_callback_mutex};
    m_exit_callback.swap(callback);
}

PseudoTerminalSnapshot PseudoTerminalImpl::getSnapshot() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return PseudoTerminalSnapshot {
        .m_state = m_state,
        .m_process_id = m_process_id,
        .m_size = m_size,
        .m_buffered_output_bytes = m_output_ring.size(),
        .m_total_bytes_read = m_total_bytes_read.load(std::memory_order_relaxed),
        .m_total_bytes_written = m_total_bytes_written.load(std::memory_order_relaxed),
        .m_exit_status = m_exit_status,
        .m_flags = this->getFlags(),
        .m_eof = m_eof,
        .m_stop_requested = this->isStopRequested(),
    };
}

template <WakeTargetKind wake_target_kind>
void PseudoTerminalImpl::notifyWakeTarget() const noexcept
{
    AnyWakeableRef target {};
    {
        std::scoped_lock lock {m_callback_mutex};
        target = std::get<std::to_underlying(wake_target_kind)>(m_wake_targets);
    }
    target.wake();
}

std::size_t PseudoTerminalImpl::availableOutputCapacity() const noexcept
{
    if (m_has_output_callback.load(std::memory_order_acquire)) {
        return std::numeric_limits<std::size_t>::max();
    }
    std::shared_lock lock {m_state_mutex};
    return m_output_ring.freeSpace();
}

std::size_t PseudoTerminalImpl::handleOutputChunk(std::string_view chunk) noexcept
{
    if (chunk.empty()) { return 0u; }

    output_callback_t callback {};
    if (m_has_output_callback.load(std::memory_order_acquire)) {
        try {
            std::scoped_lock lock {m_callback_mutex};
            callback = m_output_callback;
        } catch (...) {
            callback = {};
        }
    }

    if (callback) {
        try { callback(chunk); } catch (...) {}
        m_total_bytes_read.fetch_add(chunk.size(), std::memory_order_relaxed);
        this->notifyWakeTarget<WakeTargetKind::eOutput>();
        return chunk.size();
    }

    std::size_t pushed = 0u;
    {
        std::scoped_lock lock {m_state_mutex};
        pushed = m_output_ring.push(chunk);
    }
    if (pushed > 0u) {
        m_total_bytes_read.fetch_add(pushed, std::memory_order_relaxed);
        this->notifyWakeTarget<WakeTargetKind::eOutput>();
    }
    return pushed;
}

void PseudoTerminalImpl::handleExit(ExitStatus status) noexcept
{
    {
        std::scoped_lock lock {m_state_mutex};
        m_state = PseudoTerminalState::eExited;
        m_exit_status = status;
        m_eof = true;
    }

    exit_callback_t callback {};
    try {
        std::scoped_lock lock {m_callback_mutex};
        callback = m_exit_callback;
    } catch (...) {
        callback = {};
    }
    if (callback) {
        try { callback(status); } catch (...) {}
    }

    this->notifyWakeTarget<WakeTargetKind::eExit>();
    this->notifyWakeTarget<WakeTargetKind::eOutput>();
}

std::error_code PseudoTerminalImpl::waitImpl(std::optional<clock_t::time_point> deadline) noexcept
{
    if (this->isStopRequested()) { return {}; }
    m_backend.resetWake();
    const bool can_accept = this->canAcceptOutput();
    if (m_wake_pending.exchange(false, std::memory_order_acq_rel) or m_backend.hasPendingIo(can_accept)) {
        return {};
    }
    const auto wait_result = m_backend.wait(deadline, can_accept);
    if (not wait_result) { return wait_result.error(); }
    if (*wait_result) {
        m_backend.resetWake();
        m_wake_pending.store(false, std::memory_order_release);
    }
    return {};
}

} // namespace lcf::pty::details
