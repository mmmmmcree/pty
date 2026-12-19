#include "internal/PseudoTerminalImpl.h"

#include <pty/error.h>

#include <limits>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <utility>

namespace lcf::pty::details {

namespace {

template <typename Callback>
utils::SharedHandle<CallbackBox<Callback> *> make_callback_box(Callback callback) noexcept
{
    if (not callback) { return {}; }
    try {
        return utils::SharedHandle<CallbackBox<Callback> *>::adopt(new CallbackBox<Callback> {std::move(callback)});
    } catch (...) {
        return {};
    }
}

} // namespace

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
    if (this->isRunning()) { return make_error_code(errc::already_running); }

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
        if (m_state == PseudoTerminalState::eRunning) { m_state = PseudoTerminalState::eIdle; }
        m_process_id = 0u;
        m_eof = true;
    }
    this->wake();
}

std::error_code PseudoTerminalImpl::write(std::string_view utf8_bytes) noexcept
{
    std::scoped_lock lock {m_control_mutex};
    if (utf8_bytes.empty()) {
        if (this->isRunning()) { return {}; }
        return make_error_code(errc::not_running);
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

bool PseudoTerminalImpl::drainReadyIo() noexcept
{
    this->resetAndAcknowledgeWake();

    const PtyCallbacks callbacks {
        .m_context_p = this,
        .m_on_output_f = [](void * context_p, std::string_view chunk) noexcept -> std::size_t {
            return static_cast<PseudoTerminalImpl *>(context_p)->handleOutputChunk(chunk);
        },
        .m_on_exit_f = [](void * context_p, ExitStatus status) noexcept {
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
std::error_code PseudoTerminalImpl::waitUntil(clock_t::time_point deadline) noexcept { return this->waitImpl(deadline); }

bool PseudoTerminalImpl::canWait() const noexcept
{
    return not this->isStopRequested() and not this->hasPendingWake() and not m_backend.hasPendingIo(this->canAcceptOutput());
}

void PseudoTerminalImpl::wake() noexcept
{
    m_wake_gen.fetch_add(1u, std::memory_order_acq_rel);
    m_backend.signalWake();
}

void PseudoTerminalImpl::requestStop() noexcept
{
    m_stop_requested.store(true, std::memory_order_release);
    this->wake();
}

void PseudoTerminalImpl::setWakeTarget(WakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept
{
    const std::size_t index = std::to_underlying(wake_target_kind);
    if (index >= m_wake_targets.size()) { return; }
    std::scoped_lock lock {m_callback_mutex};
    m_wake_targets[index] = wake_target;
}

void PseudoTerminalImpl::setOutputCallback(output_callback_t callback) noexcept
{
    utils::SharedHandle<output_callback_box_t *> next_sh {};
    if (callback) {
        next_sh = make_callback_box(std::move(callback));
        if (not next_sh) { return; }
    }
    const bool has_callback = static_cast<bool>(next_sh);
    {
        std::scoped_lock lock {m_callback_mutex};
        m_output_callback_sh.swap(next_sh);
        m_has_output_callback.store(has_callback, std::memory_order_release);
    }
    if (has_callback) { this->wake(); }
}

void PseudoTerminalImpl::setExitCallback(exit_callback_t callback) noexcept
{
    utils::SharedHandle<exit_callback_box_t *> next_sh {};
    if (callback) {
        next_sh = make_callback_box(std::move(callback));
        if (not next_sh) { return; }
    }
    std::scoped_lock lock {m_callback_mutex};
    m_exit_callback_sh.swap(next_sh);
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

bool PseudoTerminalImpl::isRunning() const noexcept
{
    std::shared_lock lock {m_state_mutex};
    return m_state == PseudoTerminalState::eRunning;
}

bool PseudoTerminalImpl::hasPendingWake() const noexcept
{
    return m_wake_gen.load(std::memory_order_acquire) != m_acked_wake_gen.load(std::memory_order_acquire);
}

void PseudoTerminalImpl::resetAndAcknowledgeWake() noexcept
{
    const std::uint64_t gen = m_wake_gen.load(std::memory_order_acquire);
    m_backend.resetWake();
    if (m_wake_gen.load(std::memory_order_acquire) == gen) {
        m_acked_wake_gen.store(gen, std::memory_order_release);
    }
}

template <WakeTargetKind wake_target_kind>
void PseudoTerminalImpl::notifyWakeTarget() const noexcept
{
    utils::AnyWakeableRef target {};
    {
        std::scoped_lock lock {m_callback_mutex};
        target = std::get<std::to_underlying(wake_target_kind)>(m_wake_targets);
    }
    target.wake();
}

std::size_t PseudoTerminalImpl::availableOutputCapacity() const noexcept
{
    if (m_has_output_callback.load(std::memory_order_acquire)) { return std::numeric_limits<std::size_t>::max(); }
    std::shared_lock lock {m_state_mutex};
    return m_output_ring.freeSpace();
}

std::size_t PseudoTerminalImpl::handleOutputChunk(std::string_view chunk) noexcept
{
    if (chunk.empty()) { return 0u; }

    utils::SharedHandle<output_callback_box_t *> callback_sh {};
    if (m_has_output_callback.load(std::memory_order_acquire)) {
        std::scoped_lock lock {m_callback_mutex};
        callback_sh = m_output_callback_sh;
    }

    if (callback_sh) {
        try { callback_sh->m_callback(chunk); } catch (...) {}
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

    utils::SharedHandle<exit_callback_box_t *> callback_sh {};
    {
        std::scoped_lock lock {m_callback_mutex};
        callback_sh = m_exit_callback_sh;
    }
    if (callback_sh) { try { callback_sh->m_callback(status); } catch (...) {} }

    this->notifyWakeTarget<WakeTargetKind::eExit>();
    this->notifyWakeTarget<WakeTargetKind::eOutput>();
}

std::error_code PseudoTerminalImpl::waitImpl(std::optional<clock_t::time_point> deadline) noexcept
{
    if (this->isStopRequested()) { return {}; }
    if (this->hasPendingWake()) {
        this->resetAndAcknowledgeWake();
        return {};
    }
    const bool can_accept = this->canAcceptOutput();
    if (m_backend.hasPendingIo(can_accept)) { return {}; }
    const auto wait_result = m_backend.wait(deadline, can_accept);
    if (not wait_result) { return wait_result.error(); }
    if (*wait_result) { this->resetAndAcknowledgeWake(); }
    return {};
}

} // namespace lcf::pty::details
