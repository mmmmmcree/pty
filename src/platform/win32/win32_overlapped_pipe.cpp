#include "platform/win32/win32_overlapped_pipe.h"

#include <pty/error.h>

#include <algorithm>
#include <atomic>
#include <format>
#include <iterator>
#include <new>
#include <span>
#include <utility>

namespace lcf::pty::details {

namespace {

constexpr std::size_t k_pipe_name_buffer_chars = 96u;
constexpr DWORD k_pipe_buffer_bytes = 65536u;

std::error_code last_win32_error(DWORD code = GetLastError()) noexcept
{
    if (code != ERROR_SUCCESS) { return {static_cast<int>(code), std::system_category()}; }
    return make_error_code(errc::io_read_failed);
}

void cancel_pending_io(HANDLE handle, OVERLAPPED & overlapped) noexcept
{
    CancelIoEx(handle, &overlapped);
    DWORD ignored = 0;
    (void)GetOverlappedResult(handle, &overlapped, &ignored, TRUE);
}

} // namespace

std::expected<PipeHandlePair, std::error_code> create_overlapped_pipe_pair() noexcept
{
    static std::atomic<std::uint64_t> s_next_sequence {1u};
    const std::uint64_t sequence = s_next_sequence.fetch_add(1u, std::memory_order_relaxed);
    std::array<wchar_t, k_pipe_name_buffer_chars> pipe_name {};
    try {
        const auto result = std::format_to_n(pipe_name.begin(), std::ssize(pipe_name) - 1,
            LR"(\\.\pipe\lcf_pty_{}_{})", GetCurrentProcessId(), sequence);
        if (result.size >= std::ssize(pipe_name)) { return std::unexpected(make_error_code(errc::spawn_failed)); }
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    } catch (...) {
        return std::unexpected(make_error_code(errc::spawn_failed));
    }

    UniqueKernelHandle server_handle {CreateNamedPipeW(
        pipe_name.data(),
        PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1u, k_pipe_buffer_bytes, k_pipe_buffer_bytes, 0u, nullptr)};
    if (not server_handle) { return std::unexpected(last_win32_error()); }

    UniqueKernelHandle connect_event {CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (not connect_event) { return std::unexpected(last_win32_error()); }

    OVERLAPPED connect_overlapped {};
    connect_overlapped.hEvent = connect_event.get();
    const BOOL connected_now = ConnectNamedPipe(server_handle.get(), &connect_overlapped);
    const DWORD connect_error = connected_now ? ERROR_SUCCESS : GetLastError();
    if (not connected_now and connect_error != ERROR_IO_PENDING and connect_error != ERROR_PIPE_CONNECTED) {
        return std::unexpected(last_win32_error(connect_error));
    }

    UniqueKernelHandle client_handle {CreateFileW(
        pipe_name.data(), GENERIC_WRITE, 0u, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (not client_handle) {
        const std::error_code ec = last_win32_error();
        cancel_pending_io(server_handle.get(), connect_overlapped);
        return std::unexpected(ec);
    }

    if (connect_error == ERROR_IO_PENDING) {
        DWORD ignored = 0;
        (void)GetOverlappedResult(server_handle.get(), &connect_overlapped, &ignored, TRUE);
    }
    return PipeHandlePair {.m_read = std::move(server_handle), .m_write = std::move(client_handle)};
}

std::error_code OverlappedPipeReader::init(UniqueKernelHandle read_handle) noexcept
{
    UniqueKernelHandle event {CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (not event) { return last_win32_error(); }
    m_event = std::move(event);
    m_read_handle = std::move(read_handle);
    m_ready_offset = 0u;
    m_ready_bytes = 0u;
    m_state = OverlappedPipeState::eIdle;
    this->arm();
    return {};
}

void OverlappedPipeReader::arm() noexcept
{
    if (not m_read_handle or m_state != OverlappedPipeState::eIdle) { return; }
    ResetEvent(m_event.get());
    m_overlapped = {};
    m_overlapped.hEvent = m_event.get();

    DWORD bytes_read = 0;
    if (not ReadFile(m_read_handle.get(), m_buffer.data(), static_cast<DWORD>(m_buffer.size()), &bytes_read, &m_overlapped)) {
        m_state = (GetLastError() == ERROR_IO_PENDING) ? OverlappedPipeState::ePending : OverlappedPipeState::eEof;
        return;
    }
    if (bytes_read == 0u) { m_state = OverlappedPipeState::eEof; return; }
    m_ready_offset = 0u;
    m_ready_bytes = bytes_read;
    m_state = OverlappedPipeState::eReady;
    SetEvent(m_event.get());
}

bool OverlappedPipeReader::isReady() const noexcept
{
    if (not m_read_handle) { return false; }
    switch (m_state) {
        case OverlappedPipeState::eReady: { return m_ready_offset < m_ready_bytes; }
        case OverlappedPipeState::ePending: { return WaitForSingleObject(m_event.get(), 0u) == WAIT_OBJECT_0; }
        case OverlappedPipeState::eIdle:
        case OverlappedPipeState::eEof: { return false; }
    }
    return false;
}

bool OverlappedPipeReader::waitPending(DWORD timeout_ms) const noexcept
{
    if (m_state != OverlappedPipeState::ePending or not m_event) { return true; }
    return WaitForSingleObject(m_event.get(), timeout_ms) == WAIT_OBJECT_0;
}

std::optional<std::string_view> OverlappedPipeReader::tryPeek() noexcept
{
    if (not m_read_handle) { return std::nullopt; }
    if (m_state == OverlappedPipeState::eIdle) { this->arm(); }
    if (m_state == OverlappedPipeState::ePending) { this->completePendingRead(); }
    if (m_state == OverlappedPipeState::eReady and m_ready_offset < m_ready_bytes) {
        return std::string_view {std::span {m_buffer}.subspan(m_ready_offset, m_ready_bytes - m_ready_offset)};
    }
    return std::nullopt;
}

void OverlappedPipeReader::consume(std::size_t byte_count) noexcept
{
    if (m_state != OverlappedPipeState::eReady or byte_count == 0u) { return; }
    m_ready_offset = std::min(m_ready_bytes, m_ready_offset + byte_count);
    if (m_ready_offset >= m_ready_bytes) {
        m_ready_offset = 0u;
        m_ready_bytes = 0u;
        m_state = OverlappedPipeState::eIdle;
        this->arm();
    }
}

void OverlappedPipeReader::completePendingRead() noexcept
{
    DWORD bytes_read = 0;
    if (not GetOverlappedResult(m_read_handle.get(), &m_overlapped, &bytes_read, FALSE)) {
        if (GetLastError() != ERROR_IO_INCOMPLETE) { m_state = OverlappedPipeState::eEof; }
        return;
    }
    if (bytes_read == 0u) { m_state = OverlappedPipeState::eEof; return; }
    m_ready_offset = 0u;
    m_ready_bytes = bytes_read;
    m_state = OverlappedPipeState::eReady;
    SetEvent(m_event.get());
}

void OverlappedPipeReader::cancelAndClose() noexcept
{
    if (m_read_handle and m_state == OverlappedPipeState::ePending) {
        cancel_pending_io(m_read_handle.get(), m_overlapped);
    }
    m_event.reset();
    m_read_handle.reset();
    m_ready_offset = 0u;
    m_ready_bytes = 0u;
    m_state = OverlappedPipeState::eIdle;
}

} // namespace lcf::pty::details
