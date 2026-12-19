#pragma once

#include "platform/pty_common.h"

#include <pty/declarations/structs.h>
#include <pty/utils/handle/UniqueHandle.h>

#include <poll.h>
#include <sys/types.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <mutex>
#include <optional>
#include <span>

namespace lcf::pty::details {

inline constexpr std::size_t k_max_poll_fds = 2u;
inline constexpr std::size_t k_read_buffer_bytes = 4096u;

struct PosixFdTraits
{
    static constexpr int invalid() noexcept { return -1; }
    static constexpr bool is_valid(int fd) noexcept { return fd >= 0; }
    static void destroy(int fd) noexcept { (void)::close(fd); }
};

using UniqueFd = utils::UniqueHandle<int, PosixFdTraits>;

class PosixWakePipe
{
public:
    PosixWakePipe() noexcept { this->init(); }
    ~PosixWakePipe() noexcept = default;
    PosixWakePipe(const PosixWakePipe &) = delete;
    PosixWakePipe & operator=(const PosixWakePipe &) = delete;
public:
    void signal() const noexcept;
    void drain() const noexcept;
    int getReadFd() const noexcept { return m_read_fd_uh.get(); }
private:
    void init() noexcept;
private:
    UniqueFd m_read_fd_uh {};
#if !defined(LCF_PTY_HAS_EVENTFD)
    UniqueFd m_write_fd_uh {};
#endif
};

struct NativePseudoTerminal
{
    bool hasPendingOutput() const noexcept { return m_pending_offset < m_pending_bytes; }
    bool flushPendingOutput(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept;
    bool drainMaster(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept;
    bool pollChildExit() noexcept;
    bool finishPendingExit(const PtyCallbacks & callbacks, std::size_t & remaining_bytes, std::mutex & control_mutex, bool & reached_eof) noexcept;
    nfds_t collectPollFds(std::span<pollfd, k_max_poll_fds> poll_fds, bool include_wake, bool can_accept_output) const noexcept;

    UniqueFd m_master_fd_uh {};
    pid_t m_child_pid = -1;
    std::array<char, k_read_buffer_bytes> m_read_buffer {};
    std::size_t m_pending_offset = 0u;
    std::size_t m_pending_bytes = 0u;
    bool m_eof = false;
    std::optional<ExitStatus> m_pending_exit_status {};
    bool m_exit_reported = false;
    PosixWakePipe m_wake_pipe {};
};

} // namespace lcf::pty::details
