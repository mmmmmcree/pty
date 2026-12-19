#pragma once

#include <pty/declarations/structs.h>

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace lcf::pty::details {

inline constexpr std::string_view k_ctrl_c_bytes = "\x03";
inline constexpr std::string_view k_ctrl_d_bytes = "\x04";
inline constexpr std::string_view k_ctrl_z_bytes = "\x1A";
inline constexpr std::string_view k_enter_bytes = "\r";

struct PtyCallbacks
{
    using output_fn_t = std::size_t(*)(void *, std::string_view) noexcept;
    using exit_fn_t = void(*)(void *, ExitStatus) noexcept;
    std::size_t emitOutput(std::string_view chunk) const noexcept
    {
        if (m_on_output_f) { return m_on_output_f(m_context_p, chunk); }
        return chunk.size();
    }
    void emitExit(ExitStatus status) const noexcept { if (m_on_exit_f) { m_on_exit_f(m_context_p, status); } }

    void * m_context_p = nullptr;
    output_fn_t m_on_output_f = nullptr;
    exit_fn_t m_on_exit_f = nullptr;
};

struct SpawnResult
{
    std::uint64_t m_process_id = 0;
    TerminalSize m_size {};
};

template <std::integral TimeoutRep>
TimeoutRep compute_wait_timeout_ms(std::optional<std::chrono::steady_clock::time_point> deadline, TimeoutRep infinite_value, std::int64_t max_finite_ms) noexcept
{
    if (not deadline.has_value()) { return infinite_value; }
    const auto now = std::chrono::steady_clock::now();
    if (*deadline <= now) { return static_cast<TimeoutRep>(0); }
    const std::int64_t remaining_ms = std::chrono::ceil<std::chrono::milliseconds>(*deadline - now).count();
    return static_cast<TimeoutRep>(std::min(remaining_ms, max_finite_ms));
}

} // namespace lcf::pty::details
