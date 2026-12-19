#include "platform/PseudoTerminalBackend.h"

#include <pty/error.h>
#include <pty/utils/enum_flags.h>
#include <pty/utils/handle/adopt_out.h>

#include <algorithm>
#include <array>
#include <bit>
#include <expected>
#include <limits>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
    #define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016u
#endif

namespace lcf::pty::details {

namespace {

constexpr DWORD k_in_pipe_buffer_bytes = 16384u;
constexpr std::size_t k_write_chunk_bytes = 16384u;
constexpr DWORD k_close_wait_ms = 50u;
constexpr DWORD k_terminate_wait_ms = 200u;
constexpr DWORD k_exit_drain_timeout_ms = 50u;
constexpr std::size_t k_max_wait_handles = 3u;

using CreatePseudoConsoleFn = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, ConPtyHandle *);
using ResizePseudoConsoleFn = HRESULT(WINAPI *)(ConPtyHandle, COORD);
using ClosePseudoConsoleFn = void(WINAPI *)(ConPtyHandle);

struct Win32EnvStringsTraits
{
    static void destroy(wchar_t * block_p) noexcept { FreeEnvironmentStringsW(block_p); }
};

using UniqueEnvStrings = utils::UniqueHandle<wchar_t *, Win32EnvStringsTraits>;

struct ConPtyApi
{
    bool isAvailable() const noexcept { return m_create_f != nullptr and m_resize_f != nullptr and m_close_f != nullptr; }

    CreatePseudoConsoleFn m_create_f = nullptr;
    ResizePseudoConsoleFn m_resize_f = nullptr;
    ClosePseudoConsoleFn m_close_f = nullptr;
};

struct CaseInsensitiveWideLess
{
    bool operator()(const std::wstring & lhs, const std::wstring & rhs) const noexcept
    {
        if (lhs.empty() or rhs.empty()) { return lhs.size() < rhs.size(); }
        return CompareStringOrdinal(
            lhs.data(), static_cast<int>(lhs.size()),
            rhs.data(), static_cast<int>(rhs.size()), TRUE) == CSTR_LESS_THAN;
    }
};

using WideEnvMap = std::map<std::wstring, std::wstring, CaseInsensitiveWideLess>;

const ConPtyApi & get_conpty_api() noexcept
{
    static const ConPtyApi k_api = [] {
        ConPtyApi api {};
        const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
        if (not kernel32) { return api; }
        api.m_create_f = std::bit_cast<CreatePseudoConsoleFn>(GetProcAddress(kernel32, "CreatePseudoConsole"));
        api.m_resize_f = std::bit_cast<ResizePseudoConsoleFn>(GetProcAddress(kernel32, "ResizePseudoConsole"));
        api.m_close_f = std::bit_cast<ClosePseudoConsoleFn>(GetProcAddress(kernel32, "ClosePseudoConsole"));
        return api;
    }();
    return k_api;
}

std::error_code last_win32_error(errc fallback) noexcept
{
    const DWORD code = GetLastError();
    if (code != ERROR_SUCCESS) { return {static_cast<int>(code), std::system_category()}; }
    return make_error_code(fallback);
}

std::error_code hresult_to_error(HRESULT hr, errc fallback) noexcept
{
    if (SUCCEEDED(hr)) { return {}; }
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32) { return {static_cast<int>(HRESULT_CODE(hr)), std::system_category()}; }
    return make_error_code(fallback);
}

std::expected<std::wstring, std::error_code> utf8_to_wide(std::string_view utf8) noexcept
{
    if (utf8.empty()) { return std::wstring {}; }
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) { return std::unexpected(make_error_code(errc::invalid_argument)); }
    try {
        std::wstring wide(static_cast<std::size_t>(needed), L'\0');
        const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
        if (written != needed) { return std::unexpected(make_error_code(errc::invalid_argument)); }
        return wide;
    } catch (...) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
}

bool equals_wide_ci(std::wstring_view a, std::wstring_view b) noexcept
{
    if (a.size() != b.size()) { return false; }
    if (a.empty()) { return true; }
    return CompareStringOrdinal(
        a.data(), static_cast<int>(a.size()),
        b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

bool is_cmd_executable(std::wstring_view program) noexcept
{
    std::wstring_view base = program;
    if (const std::size_t sep = program.find_last_of(L"\\/"); sep != std::wstring_view::npos) { base = program.substr(sep + 1u); }
    return equals_wide_ci(base, L"cmd") or equals_wide_ci(base, L"cmd.exe");
}

bool is_cmd_exec_flag(std::wstring_view arg) noexcept
{
    return equals_wide_ci(arg, L"/c") or equals_wide_ci(arg, L"/k");
}

void append_quoted_arg(std::wstring & out, std::wstring_view arg)
{
    if (not arg.empty() and arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        out.append(arg);
        return;
    }
    out.push_back(L'"');
    std::size_t backslashes = 0u;
    for (const wchar_t ch : arg) {
        if (ch == L'\\') { ++backslashes; continue; }
        if (ch == L'"') {
            out.append(backslashes * 2u + 1u, L'\\');
            out.push_back(L'"');
            backslashes = 0u;
            continue;
        }
        out.append(backslashes, L'\\');
        out.push_back(ch);
        backslashes = 0u;
    }
    out.append(backslashes * 2u, L'\\');
    out.push_back(L'"');
}

std::expected<std::wstring, std::error_code> build_command_line_impl(const SpawnOptions & options)
{
    auto program_w = utf8_to_wide(options.getProgram());
    if (not program_w) { return std::unexpected(program_w.error()); }

    std::wstring cmdline;
    append_quoted_arg(cmdline, *program_w);

    const auto args = options.getArgs();
    const bool is_cmd = is_cmd_executable(*program_w);
    for (std::size_t i = 0u; i < args.size(); ++i) {
        cmdline.push_back(L' ');
        auto arg_w = utf8_to_wide(args[i]);
        if (not arg_w) { return std::unexpected(arg_w.error()); }
        const bool is_cmd_tail = is_cmd and is_cmd_exec_flag(*arg_w) and (i + 2u == args.size());
        if (not is_cmd_tail) {
            append_quoted_arg(cmdline, *arg_w);
            continue;
        }
        auto tail_w = utf8_to_wide(args[i + 1u]);
        if (not tail_w) { return std::unexpected(tail_w.error()); }
        cmdline.append(*arg_w);
        cmdline.append(L" \"");
        cmdline.append(*tail_w);
        cmdline.push_back(L'"');
        break;
    }
    return cmdline;
}

std::expected<std::wstring, std::error_code> build_command_line(const SpawnOptions & options) noexcept
{
    try { return build_command_line_impl(options); }
    catch (...) { return std::unexpected(make_error_code(errc::allocation_failed)); }
}

void load_current_environment(WideEnvMap & env_map)
{
    const UniqueEnvStrings block_uh {utils::adopt_handle, GetEnvironmentStringsW()};
    if (not block_uh) { return; }
    for (const wchar_t * cursor_p = block_uh.get(); *cursor_p != L'\0'; ) {
        const std::wstring_view entry {cursor_p};
        cursor_p += entry.size() + 1u;
        const std::size_t eq_pos = entry.find(L'=', static_cast<std::size_t>(entry.starts_with(L'=')));
        if (eq_pos == std::wstring_view::npos or eq_pos == 0u) { continue; }
        env_map.insert_or_assign(std::wstring {entry.substr(0u, eq_pos)}, std::wstring {entry.substr(eq_pos + 1u)});
    }
}

std::error_code apply_environment_overrides(WideEnvMap & env_map, std::span<const EnvironmentEntry> entries)
{
    for (const EnvironmentEntry & entry : entries) {
        auto key_w = utf8_to_wide(entry.getName());
        if (not key_w or key_w->empty() or key_w->find(L'=') != std::wstring::npos) { return make_error_code(errc::invalid_argument); }
        if (entry.isUnset()) {
            env_map.erase(*key_w);
            continue;
        }
        auto val_w = utf8_to_wide(*entry.getValue());
        if (not val_w) { return val_w.error(); }
        env_map.insert_or_assign(std::move(*key_w), std::move(*val_w));
    }
    return {};
}

std::wstring serialize_environment_block(const WideEnvMap & env_map)
{
    std::wstring block;
    for (const auto & [key, value] : env_map) {
        block.append(key);
        block.push_back(L'=');
        block.append(value);
        block.push_back(L'\0');
    }
    if (block.empty()) { block.push_back(L'\0'); }
    block.push_back(L'\0');
    return block;
}

std::expected<std::optional<std::wstring>, std::error_code> build_environment_block(const SpawnOptions & options) noexcept
{
    const bool clear_env = utils::has_flags(options.getFlags(), SpawnFlags::eClearEnvironment);
    const auto entries = options.getEnvironmentEntries();
    if (not clear_env and entries.empty()) { return std::optional<std::wstring> {}; }
    try {
        WideEnvMap env_map;
        if (not clear_env) { load_current_environment(env_map); }
        if (const std::error_code ec = apply_environment_overrides(env_map, entries)) { return std::unexpected(ec); }
        return std::optional<std::wstring> {serialize_environment_block(env_map)};
    } catch (...) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
}

std::error_code write_all_handle(HANDLE handle, std::string_view bytes) noexcept
{
    while (not bytes.empty()) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), k_write_chunk_bytes));
        DWORD written = 0;
        if (not WriteFile(handle, bytes.data(), chunk, &written, nullptr) or written == 0u) { return last_win32_error(errc::io_write_failed); }
        bytes.remove_prefix(written);
    }
    return {};
}

std::error_code terminate_process_handle(HANDLE process_handle) noexcept
{
    if (not Win32KernelHandleTraits::is_valid(process_handle)) { return make_error_code(errc::not_running); }
    if (TerminateProcess(process_handle, 1u)) { return {}; }
    if (WaitForSingleObject(process_handle, 0u) == WAIT_OBJECT_0) { return {}; }
    return last_win32_error(errc::signal_failed);
}

void terminate_process_on_close(HANDLE process_handle, PseudoTerminalFlags flags) noexcept
{
    if (not Win32KernelHandleTraits::is_valid(process_handle)) { return; }
    if (utils::has_flags(flags, PseudoTerminalFlags::eNoTerminateOnClose)) { return; }
    if (WaitForSingleObject(process_handle, k_close_wait_ms) != WAIT_TIMEOUT) { return; }
    (void)TerminateProcess(process_handle, 1u);
    (void)WaitForSingleObject(process_handle, k_terminate_wait_ms);
}

struct ScopedAttributeList
{
    ScopedAttributeList() noexcept = default;
    ~ScopedAttributeList() noexcept { this->reset(); }
    ScopedAttributeList(const ScopedAttributeList &) = delete;
    ScopedAttributeList & operator=(const ScopedAttributeList &) = delete;
    ScopedAttributeList(ScopedAttributeList &&) = delete;
    ScopedAttributeList & operator=(ScopedAttributeList &&) = delete;

    void reset() noexcept
    {
        if (m_initialized) {
            DeleteProcThreadAttributeList(this->get());
            m_initialized = false;
        }
    }
    LPPROC_THREAD_ATTRIBUTE_LIST get() noexcept { return reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(m_storage.data()); }
    std::error_code init(ConPtyHandle pseudo_console) noexcept
    {
        this->reset();
        SIZE_T required_bytes = 0u;
        (void)InitializeProcThreadAttributeList(nullptr, 1u, 0u, &required_bytes);
        if (required_bytes == 0u) { return last_win32_error(errc::spawn_failed); }
        try { m_storage.resize(required_bytes); }
        catch (...) { return make_error_code(errc::allocation_failed); }

        if (not InitializeProcThreadAttributeList(this->get(), 1u, 0u, &required_bytes)) { return last_win32_error(errc::spawn_failed); }
        m_initialized = true;
        if (not UpdateProcThreadAttribute(this->get(), 0u, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, pseudo_console, sizeof(ConPtyHandle), nullptr, nullptr)) {
            return last_win32_error(errc::spawn_failed);
        }
        return {};
    }

    std::vector<std::byte> m_storage {};
    bool m_initialized = false;
};

constexpr COORD to_win32_coord(TerminalSize size) noexcept
{
    constexpr auto k_max_coord = static_cast<std::uint16_t>(std::numeric_limits<SHORT>::max());
    return COORD {
        .X = static_cast<SHORT>(std::min<std::uint16_t>(size.getCols(), k_max_coord)),
        .Y = static_cast<SHORT>(std::min<std::uint16_t>(size.getRows(), k_max_coord)),
    };
}

} // namespace

void configure_shell_command(SpawnOptions & options, std::string_view command_line)
{
    options.setProgram("cmd.exe").addArg("/d").addArg("/s").addArg("/c").addArg(command_line);
}

void Win32ConPtyHandleTraits::destroy(ConPtyHandle handle) noexcept
{
    if (const auto & api = get_conpty_api(); api.m_close_f != nullptr and handle != nullptr) { api.m_close_f(handle); }
}

PseudoTerminalBackend::PseudoTerminalBackend() noexcept { m_native.m_wake_event_uh.reset(utils::adopt_handle, CreateEventW(nullptr, TRUE, FALSE, nullptr)); }
PseudoTerminalBackend::~PseudoTerminalBackend() noexcept = default;
void PseudoTerminalBackend::signalWake() const noexcept { if (m_native.m_wake_event_uh) { SetEvent(m_native.m_wake_event_uh.get()); } }
void PseudoTerminalBackend::resetWake() const noexcept { if (m_native.m_wake_event_uh) { ResetEvent(m_native.m_wake_event_uh.get()); } }

std::expected<SpawnResult, std::error_code> PseudoTerminalBackend::spawn(const SpawnOptions & options, TerminalSize initial_size, std::mutex & control_mutex) noexcept
{
    const auto & api = get_conpty_api();
    if (not api.isAvailable()) { return std::unexpected(make_error_code(errc::unsupported)); }

    auto cmdline = build_command_line(options);
    if (not cmdline) { return std::unexpected(cmdline.error()); }

    std::wstring cwd_w;
    if (not options.getWorkingDirectory().empty()) {
        auto expected_cwd = utf8_to_wide(options.getWorkingDirectory());
        if (not expected_cwd) { return std::unexpected(expected_cwd.error()); }
        cwd_w = std::move(*expected_cwd);
    }

    auto env_block = build_environment_block(options);
    if (not env_block) { return std::unexpected(env_block.error()); }

    UniqueKernelHandle in_read_uh {};
    UniqueKernelHandle in_write_uh {};
    if (not CreatePipe(utils::adopt_out(in_read_uh), utils::adopt_out(in_write_uh), nullptr, k_in_pipe_buffer_bytes)) {
        return std::unexpected(last_win32_error(errc::spawn_failed));
    }

    auto out_pipes = create_overlapped_pipe_pair();
    if (not out_pipes) { return std::unexpected(out_pipes.error()); }

    UniqueConPtyHandle pseudo_console_uh {};
    const HRESULT hr = api.m_create_f(to_win32_coord(initial_size), in_read_uh.get(), out_pipes->m_write_uh.get(), 0u, utils::adopt_out(pseudo_console_uh));
    if (FAILED(hr) or not pseudo_console_uh) { return std::unexpected(hresult_to_error(hr, errc::spawn_failed)); }

    ScopedAttributeList attr_list {};
    if (const std::error_code ec = attr_list.init(pseudo_console_uh.get())) { return std::unexpected(ec); }

    STARTUPINFOEXW startup_info {};
    startup_info.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    startup_info.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup_info.lpAttributeList = attr_list.get();

    DWORD creation_flags = EXTENDED_STARTUPINFO_PRESENT;
    void * env_p = nullptr;
    if (env_block->has_value()) {
        creation_flags |= CREATE_UNICODE_ENVIRONMENT;
        env_p = static_cast<void *>((**env_block).data());
    }
    const wchar_t * cwd_p = nullptr;
    if (not cwd_w.empty()) { cwd_p = cwd_w.c_str(); }

    PROCESS_INFORMATION proc_info {};
    const BOOL created = CreateProcessW(nullptr, cmdline->data(), nullptr, nullptr, FALSE, creation_flags, env_p, cwd_p, &startup_info.StartupInfo, &proc_info);
    if (not created) {
        const std::error_code ec = last_win32_error(errc::spawn_failed);
        out_pipes->m_read_uh.reset();
        in_write_uh.reset();
        return std::unexpected(ec);
    }

    UniqueKernelHandle process_uh {utils::adopt_handle, proc_info.hProcess};
    UniqueKernelHandle thread_uh {utils::adopt_handle, proc_info.hThread};
    thread_uh.reset();
    in_read_uh.reset();
    out_pipes->m_write_uh.reset();

    if (const std::error_code ec = m_native.m_out_pipe.init(std::move(out_pipes->m_read_uh))) {
        in_write_uh.reset();
        pseudo_console_uh.reset();
        (void)TerminateProcess(process_uh.get(), 1u);
        return std::unexpected(ec);
    }

    const std::uint64_t process_id = static_cast<std::uint64_t>(proc_info.dwProcessId);
    {
        std::scoped_lock lock {control_mutex};
        m_native.m_pseudo_console_uh = std::move(pseudo_console_uh);
        m_native.m_in_write_uh = std::move(in_write_uh);
        m_native.m_process_uh = std::move(process_uh);
    }
    m_native.m_pending_exit_status.reset();
    m_native.m_exit_reported = false;
    return SpawnResult {.m_process_id = process_id, .m_size = initial_size};
}

void PseudoTerminalBackend::close(PseudoTerminalFlags flags, std::mutex & control_mutex) noexcept
{
    UniqueConPtyHandle pseudo_console_uh {};
    UniqueKernelHandle process_uh {};
    {
        std::scoped_lock lock {control_mutex};
        m_native.m_in_write_uh.reset();
        pseudo_console_uh = std::move(m_native.m_pseudo_console_uh);
        process_uh = std::move(m_native.m_process_uh);
    }

    m_native.m_out_pipe.cancelAndClose();
    pseudo_console_uh.reset();
    terminate_process_on_close(process_uh.get(), flags);
    process_uh.reset();

    m_native.m_pending_exit_status.reset();
    m_native.m_exit_reported = false;
}

std::error_code PseudoTerminalBackend::write(std::string_view utf8_bytes) noexcept
{
    if (not m_native.m_in_write_uh) { return make_error_code(errc::not_running); }
    return write_all_handle(m_native.m_in_write_uh.get(), utf8_bytes);
}

std::error_code PseudoTerminalBackend::resize(TerminalSize size) noexcept
{
    const auto & api = get_conpty_api();
    if (not api.isAvailable()) { return make_error_code(errc::unsupported); }
    if (not m_native.m_pseudo_console_uh) { return make_error_code(errc::not_running); }
    return hresult_to_error(api.m_resize_f(m_native.m_pseudo_console_uh.get(), to_win32_coord(size)), errc::resize_failed);
}

std::error_code PseudoTerminalBackend::sendSignal(ControlSignal signal) noexcept
{
    switch (signal) {
        case ControlSignal::eInterrupt: { return this->write(k_ctrl_c_bytes); }
        case ControlSignal::eEof: { return this->write(k_ctrl_d_bytes); }
        case ControlSignal::eSuspend: { return this->write(k_ctrl_z_bytes); }
        case ControlSignal::eTerminate:
        case ControlSignal::eKill: { return terminate_process_handle(m_native.m_process_uh.get()); }
    }
    return make_error_code(errc::invalid_argument);
}

bool PseudoTerminalBackend::readReadyIo(const PtyCallbacks & callbacks, std::size_t max_output_bytes, std::mutex & control_mutex, bool & reached_eof) noexcept
{
    reached_eof = false;
    std::size_t remaining = max_output_bytes;
    bool processed = m_native.drainReadyPipe(callbacks, remaining);
    if (m_native.checkAndBeginExitTeardown(control_mutex)) { processed = true; }
    if (m_native.finishPendingExit(callbacks, remaining, reached_eof)) { processed = true; }
    return processed;
}

bool PseudoTerminalBackend::hasPendingIo(bool can_accept_output) const noexcept
{
    if (can_accept_output and m_native.m_out_pipe.isReady()) { return true; }
    if (m_native.m_process_uh and WaitForSingleObject(m_native.m_process_uh.get(), 0u) == WAIT_OBJECT_0) { return true; }
    return m_native.m_pending_exit_status.has_value() and not m_native.m_exit_reported and m_native.m_out_pipe.isEof();
}

std::expected<bool, std::error_code> PseudoTerminalBackend::wait(std::optional<clock_t::time_point> deadline, bool can_accept_output) const noexcept
{
    std::array<HANDLE, k_max_wait_handles> handles {};
    DWORD count = 0;
    if (m_native.m_wake_event_uh) { handles[count++] = m_native.m_wake_event_uh.get(); }
    if (can_accept_output and m_native.m_out_pipe.isWaitable()) { handles[count++] = m_native.m_out_pipe.getEvent(); }
    if (m_native.m_process_uh) { handles[count++] = m_native.m_process_uh.get(); }
    if (count == 0u) { return false; }

    const DWORD timeout_ms = compute_wait_timeout_ms<DWORD>(deadline, INFINITE, static_cast<std::int64_t>(INFINITE - 1u));
    const DWORD wait_result = WaitForMultipleObjects(count, handles.data(), FALSE, timeout_ms);
    if (wait_result == WAIT_FAILED) { return std::unexpected(std::error_code {static_cast<int>(GetLastError()), std::system_category()}); }
    return wait_result == WAIT_OBJECT_0 and m_native.m_wake_event_uh.isValid();
}

bool NativePseudoTerminal::drainReadyPipe(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept
{
    bool processed = false;
    while (remaining_bytes > 0u) {
        const std::optional<std::string_view> chunk = m_out_pipe.tryPeek();
        if (not chunk.has_value()) { break; }
        const std::size_t accepted = callbacks.emitOutput(chunk->substr(0u, std::min(chunk->size(), remaining_bytes)));
        if (accepted == 0u) { break; }
        m_out_pipe.consume(accepted);
        remaining_bytes -= accepted;
        processed = true;
    }
    return processed;
}

bool NativePseudoTerminal::checkAndBeginExitTeardown(std::mutex & control_mutex) noexcept
{
    if (not m_process_uh or m_pending_exit_status.has_value()) { return false; }
    if (WaitForSingleObject(m_process_uh.get(), 0u) != WAIT_OBJECT_0) { return false; }

    DWORD raw_exit_code = 0;
    (void)GetExitCodeProcess(m_process_uh.get(), &raw_exit_code);
    m_pending_exit_status = ExitStatus {.m_code = static_cast<std::int32_t>(raw_exit_code), .m_signal = 0};

    UniqueConPtyHandle pseudo_console_uh {};
    {
        std::scoped_lock lock {control_mutex};
        m_in_write_uh.reset();
        pseudo_console_uh = std::move(m_pseudo_console_uh);
        m_process_uh.reset();
    }
    pseudo_console_uh.reset();
    return true;
}

bool NativePseudoTerminal::finishPendingExit(const PtyCallbacks & callbacks, std::size_t & remaining_bytes, bool & reached_eof) noexcept
{
    if (not m_pending_exit_status.has_value() or m_exit_reported) { return false; }

    bool processed = false;
    while (remaining_bytes > 0u and not m_out_pipe.isEof()) {
        if (this->drainReadyPipe(callbacks, remaining_bytes)) { processed = true; continue; }
        if (not m_out_pipe.waitPending(k_exit_drain_timeout_ms)) { break; }
        if (this->drainReadyPipe(callbacks, remaining_bytes)) { processed = true; continue; }
        break;
    }
    if (not m_out_pipe.isEof()) { return processed; }

    m_out_pipe.cancelAndClose();
    m_exit_reported = true;
    reached_eof = true;
    callbacks.emitExit(*m_pending_exit_status);
    return true;
}

} // namespace lcf::pty::details
