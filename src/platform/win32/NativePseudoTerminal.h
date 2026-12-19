#pragma once

#include "platform/pty_common.h"
#include "platform/win32/win32_overlapped_pipe.h"

#include <pty/declarations/structs.h>
#include <pty/utils/handle/UniqueHandle.h>

#include <cstddef>
#include <mutex>
#include <optional>

namespace lcf::pty::details {

using ConPtyHandle = void *;

struct Win32ConPtyHandleTraits
{
    static constexpr ConPtyHandle invalid() noexcept { return nullptr; }
    static void destroy(ConPtyHandle handle) noexcept;
};

using UniqueConPtyHandle = utils::UniqueHandle<ConPtyHandle, Win32ConPtyHandleTraits>;

struct NativePseudoTerminal
{
    bool drainReadyPipe(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept;
    bool checkAndBeginExitTeardown(std::mutex & control_mutex) noexcept;
    bool finishPendingExit(const PtyCallbacks & callbacks, std::size_t & remaining_bytes, bool & reached_eof) noexcept;

    UniqueConPtyHandle m_pseudo_console_uh {};
    UniqueKernelHandle m_in_write_uh {};
    UniqueKernelHandle m_process_uh {};
    OverlappedPipeReader m_out_pipe {};
    UniqueKernelHandle m_wake_event_uh {};
    std::optional<ExitStatus> m_pending_exit_status {};
    bool m_exit_reported = false;
};

} // namespace lcf::pty::details
