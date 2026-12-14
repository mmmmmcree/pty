#pragma once

#include "platform/pty_common.h"

#include <pty/declarations/structs.h>
#include <pty/utils/UniqueHandle.h>

#include <poll.h>
#include <sys/types.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace lcf::pty::details {

inline constexpr std::size_t k_max_poll_fds = 2u;

struct PosixFdTraits
{
    static constexpr int invalid() noexcept { return -1; }
    static constexpr bool isValid(int fd) noexcept { return fd >= 0; }
    static void close(int fd) noexcept { (void)::close(fd); }
};

using UniqueFd = UniqueHandle<int, PosixFdTraits>;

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
    int getReadFd() const noexcept { return m_read_fd.get(); }
private:
    void init() noexcept;
private:
    UniqueFd m_read_fd {};
#if !defined(LCF_PTY_HAS_EVENTFD)
    UniqueFd m_write_fd {};
#endif
};

struct NativePseudoTerminal
{
    bool drainMaster(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept;
    bool pollChildExit() noexcept;
    bool reapAfterEof() noexcept;
    bool finishPendingExit(
        const PtyCallbacks & callbacks, std::size_t & remaining_bytes,
        std::mutex & control_mutex, bool & reached_eof) noexcept;
    nfds_t collectPollFds(std::span<pollfd, k_max_poll_fds> poll_fds, bool include_wake, bool can_accept_output) const noexcept;

    UniqueFd m_master_fd {};
    pid_t m_child_pid = -1;
    std::uint64_t m_process_id = 0;
    bool m_eof = false;
    std::optional<ExitStatus> m_pending_exit_status {};
    bool m_exit_reported = false;
    PosixWakePipe m_wake_pipe {};
};

} // namespace lcf::pty::details
