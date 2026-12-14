#pragma once

#include <pty/utils/UniqueHandle.h>

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <system_error>

namespace lcf::pty::details {

inline constexpr std::size_t k_pipe_read_buffer_bytes = 4096u;

struct Win32KernelHandleTraits
{
    static constexpr HANDLE invalid() noexcept { return nullptr; }
    static bool isValid(HANDLE handle) noexcept { return handle != nullptr and handle != INVALID_HANDLE_VALUE; }
    static void close(HANDLE handle) noexcept { CloseHandle(handle); }
};

using UniqueKernelHandle = UniqueHandle<HANDLE, Win32KernelHandleTraits>;

enum class OverlappedPipeState : std::uint8_t
{
    eIdle = 0,
    ePending,
    eReady,
    eEof,
};

struct PipeHandlePair
{
    UniqueKernelHandle m_read {};
    UniqueKernelHandle m_write {};
};

std::expected<PipeHandlePair, std::error_code> create_overlapped_pipe_pair() noexcept;

class OverlappedPipeReader
{
public:
    OverlappedPipeReader() noexcept = default;
    ~OverlappedPipeReader() noexcept { this->cancelAndClose(); }
    OverlappedPipeReader(const OverlappedPipeReader &) = delete;
    OverlappedPipeReader & operator=(const OverlappedPipeReader &) = delete;
    OverlappedPipeReader(OverlappedPipeReader &&) = delete;
    OverlappedPipeReader & operator=(OverlappedPipeReader &&) = delete;
public:
    std::error_code init(UniqueKernelHandle read_handle) noexcept;
    void arm() noexcept;
    bool isReady() const noexcept;
    bool isEof() const noexcept { return not m_read_handle or m_state == OverlappedPipeState::eEof; }
    bool waitPending(DWORD timeout_ms) const noexcept;
    std::optional<std::string_view> tryPeek() noexcept;
    void consume(std::size_t byte_count) noexcept;
    void cancelAndClose() noexcept;
    HANDLE getEvent() const noexcept { return m_event.get(); }
    bool isWaitable() const noexcept { return m_event.isValid() and m_read_handle.isValid() and m_state != OverlappedPipeState::eEof; }
private:
    void completePendingRead() noexcept;
private:
    UniqueKernelHandle m_read_handle {};
    UniqueKernelHandle m_event {};
    OVERLAPPED m_overlapped {};
    std::array<char, k_pipe_read_buffer_bytes> m_buffer {};
    std::size_t m_ready_offset = 0;
    std::size_t m_ready_bytes = 0;
    OverlappedPipeState m_state = OverlappedPipeState::eIdle;
};

} // namespace lcf::pty::details
