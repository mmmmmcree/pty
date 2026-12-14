#pragma once

#include "platform/pty_common.h"
#include "platform/win32/win32_overlapped_pipe.h"

#include <pty/declarations/structs.h>
#include <pty/utils/UniqueHandle.h>

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

namespace lcf::pty::details {

using ConPtyHandle = void *;

struct Win32ConPtyHandleTraits
{
    static constexpr ConPtyHandle invalid() noexcept { return nullptr; }
    static void close(ConPtyHandle handle) noexcept;
};

using UniqueConPtyHandle = UniqueHandle<ConPtyHandle, Win32ConPtyHandleTraits>;

struct NativePseudoTerminal
{
    bool drainReadyPipe(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept;
    bool checkAndBeginExitTeardown(std::mutex & control_mutex) noexcept;
    bool finishPendingExit(const PtyCallbacks & callbacks, std::size_t & remaining_bytes, bool & reached_eof) noexcept;

    UniqueConPtyHandle m_pseudo_console {};
    UniqueKernelHandle m_in_write {};
    UniqueKernelHandle m_process_handle {};
    OverlappedPipeReader m_out_pipe {};
    UniqueKernelHandle m_wake_event {};
    std::uint64_t m_process_id = 0;
    std::optional<ExitStatus> m_pending_exit_status {};
    bool m_exit_reported = false;
};

} // namespace lcf::pty::details
