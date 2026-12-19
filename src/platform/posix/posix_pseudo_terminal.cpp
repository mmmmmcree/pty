#include "platform/PseudoTerminalBackend.h"

#include <pty/error.h>
#include <pty/utils/enum_flags.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#if defined(LCF_PTY_HAS_EVENTFD)
    #include <sys/eventfd.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <limits>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

extern char ** environ;

namespace lcf::pty::details {

namespace {

constexpr int k_close_grace_iterations = 10;
constexpr auto k_close_grace_step = std::chrono::milliseconds(5);
constexpr int k_eof_reap_poll_ms = 10;
#if defined(LCF_PTY_HAS_EVENTFD)
constexpr std::uint64_t k_wake_signal = 1u;
constexpr std::size_t k_wake_drain_buffer_bytes = sizeof(k_wake_signal);
#else
constexpr char k_wake_signal = 1;
constexpr std::size_t k_wake_drain_buffer_bytes = 64u;
#endif

using PosixEnvMap = std::map<std::string, std::string>;

struct PreparedEnvironment
{
    bool m_custom = false;
    std::vector<std::string> m_storage {};
    std::vector<char *> m_ptrs {};
};

struct PreparedSpawn
{
    std::string m_program {};
    std::string m_working_directory {};
    std::vector<std::string> m_arg_storage {};
    std::vector<char *> m_argv_ptrs {};
    PreparedEnvironment m_env {};
};

void set_cloexec(int fd) noexcept
{
    if (fd < 0) { return; }
    const int flags = ::fcntl(fd, F_GETFD);
    if (flags >= 0) { (void)::fcntl(fd, F_SETFD, flags | FD_CLOEXEC); }
}

void set_nonblock(int fd) noexcept
{
    if (fd < 0) { return; }
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags >= 0) { (void)::fcntl(fd, F_SETFL, flags | O_NONBLOCK); }
}

std::error_code last_posix_error(errc fallback) noexcept
{
    if (errno != 0) { return {errno, std::generic_category()}; }
    return make_error_code(fallback);
}

std::error_code write_all_fd(int fd, std::string_view bytes) noexcept
{
    if (fd < 0) { return make_error_code(errc::not_running); }
    while (not bytes.empty()) {
        const ssize_t written = ::write(fd, bytes.data(), bytes.size());
        if (written > 0) { bytes.remove_prefix(static_cast<std::size_t>(written)); continue; }
        if (written < 0 and errno == EINTR) { continue; }
        if (written < 0 and (errno == EAGAIN or errno == EWOULDBLOCK)) {
            pollfd out_fd {.fd = fd, .events = POLLOUT, .revents = 0};
            if (::poll(&out_fd, 1, -1) < 0 and errno != EINTR) { return last_posix_error(errc::io_write_failed); }
            continue;
        }
        return last_posix_error(errc::io_write_failed);
    }
    return {};
}

std::expected<std::string, std::error_code> resolve_slave_name(int master_fd) noexcept
{
#if defined(__linux__)
    std::array<char, 256> buffer {};
    if (::ptsname_r(master_fd, buffer.data(), buffer.size()) != 0) { return std::unexpected(last_posix_error(errc::spawn_failed)); }
    try { return std::string {buffer.data()}; }
    catch (...) { return std::unexpected(make_error_code(errc::allocation_failed)); }
#else
    static std::mutex s_ptsname_mutex {};
    std::scoped_lock lock {s_ptsname_mutex};
    const char * name_p = ::ptsname(master_fd);
    if (not name_p) { return std::unexpected(last_posix_error(errc::spawn_failed)); }
    try { return std::string {name_p}; }
    catch (...) { return std::unexpected(make_error_code(errc::allocation_failed)); }
#endif
}

void load_current_environment(PosixEnvMap & env_map)
{
    if (not environ) { return; }
    for (char ** cursor_p = environ; *cursor_p != nullptr; ++cursor_p) {
        const std::string_view entry {*cursor_p};
        const std::size_t eq_pos = entry.find('=');
        if (eq_pos == std::string_view::npos or eq_pos == 0u) { continue; }
        env_map.insert_or_assign(std::string {entry.substr(0u, eq_pos)}, std::string {entry.substr(eq_pos + 1u)});
    }
}

std::error_code apply_environment_overrides(PosixEnvMap & env_map, std::span<const EnvironmentEntry> entries)
{
    for (const EnvironmentEntry & entry : entries) {
        const std::string_view name = entry.getName();
        if (name.empty() or name.find('=') != std::string_view::npos) { return make_error_code(errc::invalid_argument); }
        if (entry.isUnset()) {
            env_map.erase(std::string {name});
            continue;
        }
        env_map.insert_or_assign(std::string {name}, std::string {*entry.getValue()});
    }
    return {};
}

PreparedEnvironment serialize_environment(const PosixEnvMap & env_map)
{
    PreparedEnvironment prepared {.m_custom = true};
    prepared.m_storage.reserve(env_map.size());
    prepared.m_ptrs.reserve(env_map.size() + 1u);
    for (const auto & [key, value] : env_map) {
        prepared.m_storage.push_back(key + "=" + value);
        prepared.m_ptrs.push_back(prepared.m_storage.back().data());
    }
    prepared.m_ptrs.push_back(nullptr);
    return prepared;
}

std::expected<PreparedEnvironment, std::error_code> prepare_environment(const SpawnOptions & options) noexcept
{
    const bool clear_env = utils::has_flags(options.getFlags(), SpawnFlags::eClearEnvironment);
    const auto entries = options.getEnvironmentEntries();
    if (not clear_env and entries.empty()) { return PreparedEnvironment {}; }
    try {
        PosixEnvMap env_map;
        if (not clear_env) { load_current_environment(env_map); }
        if (const std::error_code ec = apply_environment_overrides(env_map, entries)) { return std::unexpected(ec); }
        return serialize_environment(env_map);
    } catch (...) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
}

std::expected<PreparedSpawn, std::error_code> prepare_spawn(const SpawnOptions & options) noexcept
{
    auto env = prepare_environment(options);
    if (not env) { return std::unexpected(env.error()); }
    try {
        PreparedSpawn out {};
        out.m_program.assign(options.getProgram());
        out.m_working_directory.assign(options.getWorkingDirectory());
        out.m_arg_storage.reserve(options.getArgs().size() + 1u);
        out.m_arg_storage.push_back(out.m_program);
        for (const std::string & arg : options.getArgs()) { out.m_arg_storage.push_back(arg); }
        out.m_argv_ptrs.reserve(out.m_arg_storage.size() + 1u);
        for (std::string & arg : out.m_arg_storage) { out.m_argv_ptrs.push_back(arg.data()); }
        out.m_argv_ptrs.push_back(nullptr);
        out.m_env = std::move(*env);
        return out;
    } catch (...) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
}

ExitStatus decode_wait_status(int raw_status) noexcept
{
    if (WIFEXITED(raw_status)) { return ExitStatus {.m_code = static_cast<std::int32_t>(WEXITSTATUS(raw_status)), .m_signal = 0}; }
    if (WIFSIGNALED(raw_status)) {
        const int sig = WTERMSIG(raw_status);
        return ExitStatus {.m_code = static_cast<std::int32_t>(128 + sig), .m_signal = static_cast<std::int32_t>(sig)};
    }
    return {};
}

void write_exec_errno(int fd, int err_value) noexcept
{
    const char * bytes_p = reinterpret_cast<const char *>(&err_value);
    std::size_t remaining = sizeof(err_value);
    while (remaining > 0u) {
        const ssize_t n = ::write(fd, bytes_p, remaining);
        if (n < 0 and errno == EINTR) { continue; }
        if (n <= 0) { break; }
        bytes_p += n;
        remaining -= static_cast<std::size_t>(n);
    }
}

[[noreturn]] void fail_child_exec(int err_write_fd, int code) noexcept
{
    write_exec_errno(err_write_fd, code);
    ::_exit(127);
}

[[noreturn]] void run_child_process(const std::string & slave_name, PreparedSpawn & prepared, int err_write_fd) noexcept
{
    if (::setsid() < 0) { fail_child_exec(err_write_fd, errno); }
    const int slave_fd = ::open(slave_name.c_str(), O_RDWR);
    if (slave_fd < 0) { fail_child_exec(err_write_fd, errno); }
#if defined(TIOCSCTTY)
    (void)::ioctl(slave_fd, TIOCSCTTY, 0);
#endif
    if (::dup2(slave_fd, STDIN_FILENO) < 0 or ::dup2(slave_fd, STDOUT_FILENO) < 0 or ::dup2(slave_fd, STDERR_FILENO) < 0) { fail_child_exec(err_write_fd, errno); }
    if (slave_fd > STDERR_FILENO) { (void)::close(slave_fd); }

    sigset_t empty_mask {};
    sigemptyset(&empty_mask);
    (void)::sigprocmask(SIG_SETMASK, &empty_mask, nullptr);
    for (const int sig : {SIGINT, SIGQUIT, SIGTERM, SIGTSTP, SIGPIPE, SIGCHLD}) { (void)std::signal(sig, SIG_DFL); }
    if (not prepared.m_working_directory.empty() and ::chdir(prepared.m_working_directory.c_str()) != 0) { fail_child_exec(err_write_fd, errno); }
    if (prepared.m_env.m_custom) { environ = prepared.m_env.m_ptrs.data(); }

    ::execvp(prepared.m_program.c_str(), prepared.m_argv_ptrs.data());
    fail_child_exec(err_write_fd, errno);
}

void reap_or_terminate_child(pid_t child_pid, PseudoTerminalFlags flags) noexcept
{
    if (child_pid <= 0) { return; }
    int status = 0;
    if (utils::has_flags(flags, PseudoTerminalFlags::eNoTerminateOnClose)) {
        (void)::waitpid(child_pid, &status, WNOHANG);
        return;
    }
    if (::waitpid(child_pid, &status, WNOHANG) != 0) { return; }

    (void)::kill(-child_pid, SIGTERM);
    for (int i = 0; i < k_close_grace_iterations; ++i) {
        if (::waitpid(child_pid, &status, WNOHANG) == child_pid) { return; }
        std::this_thread::sleep_for(k_close_grace_step);
    }
    (void)::kill(-child_pid, SIGKILL);
    while (::waitpid(child_pid, &status, 0) < 0 and errno == EINTR) {}
}

std::error_code send_posix_signal(pid_t child_pid, ControlSignal signal) noexcept
{
    if (child_pid <= 0) { return make_error_code(errc::not_running); }
    int posix_sig = SIGKILL;
    if (signal == ControlSignal::eTerminate) { posix_sig = SIGTERM; }
    if (::kill(-child_pid, posix_sig) != 0 and errno != ESRCH) { return last_posix_error(errc::signal_failed); }
    return {};
}

} // namespace

void configure_shell_command(SpawnOptions & options, std::string_view command_line)
{
    options.setProgram("/bin/sh").addArg("-c").addArg(command_line);
}

void PosixWakePipe::signal() const noexcept
{
#if defined(LCF_PTY_HAS_EVENTFD)
    const int write_fd = m_read_fd_uh.get();
#else
    const int write_fd = m_write_fd_uh.get();
#endif
    if (write_fd < 0) { return; }
    while (::write(write_fd, &k_wake_signal, sizeof(k_wake_signal)) < 0 and errno == EINTR) {}
}

void PosixWakePipe::drain() const noexcept
{
    if (not m_read_fd_uh) { return; }
    std::array<char, k_wake_drain_buffer_bytes> drain_buffer {};
    while (true) {
        const ssize_t count = ::read(m_read_fd_uh.get(), drain_buffer.data(), drain_buffer.size());
        if (count == 0 or (count < 0 and errno != EINTR)) { break; }
    }
}

void PosixWakePipe::init() noexcept
{
#if defined(LCF_PTY_HAS_EVENTFD)
    m_read_fd_uh.reset(utils::adopt_handle, ::eventfd(0u, EFD_NONBLOCK | EFD_CLOEXEC));
#else
    std::array<int, 2> pipe_fds {-1, -1};
    if (::pipe(pipe_fds.data()) != 0) { return; }
    for (const int fd : pipe_fds) {
        set_cloexec(fd);
        set_nonblock(fd);
    }
    m_read_fd_uh.reset(utils::adopt_handle, pipe_fds[0]);
    m_write_fd_uh.reset(utils::adopt_handle, pipe_fds[1]);
#endif
}

PseudoTerminalBackend::PseudoTerminalBackend() noexcept = default;
PseudoTerminalBackend::~PseudoTerminalBackend() noexcept = default;
void PseudoTerminalBackend::signalWake() const noexcept { m_native.m_wake_pipe.signal(); }
void PseudoTerminalBackend::resetWake() const noexcept { m_native.m_wake_pipe.drain(); }

std::expected<SpawnResult, std::error_code> PseudoTerminalBackend::spawn(const SpawnOptions & options, TerminalSize initial_size, std::mutex & control_mutex) noexcept
{
    UniqueFd master_fd_uh {utils::adopt_handle, ::posix_openpt(O_RDWR | O_NOCTTY)};
    if (not master_fd_uh) { return std::unexpected(last_posix_error(errc::spawn_failed)); }
    set_cloexec(master_fd_uh.get());

    if (::grantpt(master_fd_uh.get()) != 0 or ::unlockpt(master_fd_uh.get()) != 0) { return std::unexpected(last_posix_error(errc::spawn_failed)); }
    auto slave_name = resolve_slave_name(master_fd_uh.get());
    if (not slave_name) { return std::unexpected(slave_name.error()); }

    struct winsize ws {};
    ws.ws_col = initial_size.getCols();
    ws.ws_row = initial_size.getRows();
    (void)::ioctl(master_fd_uh.get(), TIOCSWINSZ, &ws);

    auto prepared = prepare_spawn(options);
    if (not prepared) { return std::unexpected(prepared.error()); }

    std::array<int, 2> raw_err_pipe {-1, -1};
    if (::pipe(raw_err_pipe.data()) != 0) { return std::unexpected(last_posix_error(errc::spawn_failed)); }
    UniqueFd err_read_uh {utils::adopt_handle, raw_err_pipe[0]};
    UniqueFd err_write_uh {utils::adopt_handle, raw_err_pipe[1]};
    set_cloexec(err_read_uh.get());
    set_cloexec(err_write_uh.get());

    const pid_t pid = ::fork();
    if (pid < 0) { return std::unexpected(last_posix_error(errc::spawn_failed)); }
    if (pid == 0) {
        err_read_uh.reset();
        master_fd_uh.reset();
        run_child_process(*slave_name, *prepared, err_write_uh.get());
    }

    err_write_uh.reset();
    int child_errno = 0;
    ssize_t err_bytes = 0;
    while ((err_bytes = ::read(err_read_uh.get(), &child_errno, sizeof(child_errno))) < 0 and errno == EINTR) {}
    err_read_uh.reset();

    if (err_bytes > 0) {
        int ignored = 0;
        while (::waitpid(pid, &ignored, 0) < 0 and errno == EINTR) {}
        if (child_errno == 0) { child_errno = ENOENT; }
        return std::unexpected(std::error_code {child_errno, std::generic_category()});
    }

    set_nonblock(master_fd_uh.get());
    const std::uint64_t process_id = static_cast<std::uint64_t>(pid);
    {
        std::scoped_lock lock {control_mutex};
        m_native.m_master_fd_uh = std::move(master_fd_uh);
        m_native.m_child_pid = pid;
    }
    m_native.m_pending_offset = 0u;
    m_native.m_pending_bytes = 0u;
    m_native.m_eof = false;
    m_native.m_pending_exit_status.reset();
    m_native.m_exit_reported = false;
    return SpawnResult {.m_process_id = process_id, .m_size = initial_size};
}

void PseudoTerminalBackend::close(PseudoTerminalFlags flags, std::mutex & control_mutex) noexcept
{
    UniqueFd master_fd_uh {};
    pid_t child_pid = -1;
    {
        std::scoped_lock lock {control_mutex};
        master_fd_uh = std::move(m_native.m_master_fd_uh);
        child_pid = std::exchange(m_native.m_child_pid, -1);
    }
    master_fd_uh.reset();
    reap_or_terminate_child(child_pid, flags);

    m_native.m_pending_offset = 0u;
    m_native.m_pending_bytes = 0u;
    m_native.m_eof = false;
    m_native.m_pending_exit_status.reset();
    m_native.m_exit_reported = false;
}

std::error_code PseudoTerminalBackend::write(std::string_view utf8_bytes) noexcept
{
    if (not m_native.m_master_fd_uh) { return make_error_code(errc::not_running); }
    return write_all_fd(m_native.m_master_fd_uh.get(), utf8_bytes);
}

std::error_code PseudoTerminalBackend::resize(TerminalSize size) noexcept
{
    if (not m_native.m_master_fd_uh) { return make_error_code(errc::not_running); }
    struct winsize ws {};
    ws.ws_col = size.getCols();
    ws.ws_row = size.getRows();
    if (::ioctl(m_native.m_master_fd_uh.get(), TIOCSWINSZ, &ws) != 0) { return last_posix_error(errc::resize_failed); }
    return {};
}

std::error_code PseudoTerminalBackend::sendSignal(ControlSignal signal) noexcept
{
    switch (signal) {
        case ControlSignal::eInterrupt: { return this->write(k_ctrl_c_bytes); }
        case ControlSignal::eEof: { return this->write(k_ctrl_d_bytes); }
        case ControlSignal::eSuspend: { return this->write(k_ctrl_z_bytes); }
        case ControlSignal::eTerminate:
        case ControlSignal::eKill: { return send_posix_signal(m_native.m_child_pid, signal); }
    }
    return make_error_code(errc::invalid_argument);
}

bool PseudoTerminalBackend::readReadyIo(const PtyCallbacks & callbacks, std::size_t max_output_bytes, std::mutex & control_mutex, bool & reached_eof) noexcept
{
    reached_eof = false;
    std::size_t remaining = max_output_bytes;
    bool processed = m_native.drainMaster(callbacks, remaining);
    if (m_native.pollChildExit()) { processed = true; }
    if (m_native.finishPendingExit(callbacks, remaining, control_mutex, reached_eof)) { processed = true; }
    return processed;
}

bool PseudoTerminalBackend::hasPendingIo(bool can_accept_output) const noexcept
{
    if (can_accept_output and m_native.hasPendingOutput()) { return true; }
    if (m_native.m_pending_exit_status.has_value() and not m_native.m_exit_reported) {
        if (can_accept_output or (m_native.m_eof and not m_native.hasPendingOutput())) { return true; }
    }
    if (not can_accept_output) { return false; }
    std::array<pollfd, k_max_poll_fds> poll_fds {};
    const nfds_t count = m_native.collectPollFds(poll_fds, false, can_accept_output);
    if (count == 0u or ::poll(poll_fds.data(), count, 0) <= 0) { return false; }
    return (poll_fds[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0;
}

std::expected<bool, std::error_code> PseudoTerminalBackend::wait(std::optional<clock_t::time_point> deadline, bool can_accept_output) const noexcept
{
    std::array<pollfd, k_max_poll_fds> poll_fds {};
    const bool has_wake = m_native.m_wake_pipe.getReadFd() >= 0;
    const nfds_t count = m_native.collectPollFds(poll_fds, has_wake, can_accept_output);
    if (count == 0u) { return false; }

    while (true) {
        int timeout_ms = compute_wait_timeout_ms<int>(deadline, -1, std::numeric_limits<int>::max());
        if (m_native.m_eof and m_native.m_child_pid > 0 and not m_native.m_pending_exit_status.has_value()) {
            if (timeout_ms < 0) { timeout_ms = k_eof_reap_poll_ms; }
            else { timeout_ms = std::min(timeout_ms, k_eof_reap_poll_ms); }
        }
        const int ready = ::poll(poll_fds.data(), count, timeout_ms);
        if (ready < 0 and errno == EINTR) { continue; }
        if (ready < 0) { return std::unexpected(std::error_code {errno, std::generic_category()}); }
        return ready > 0 and has_wake and (poll_fds[0].revents & POLLIN) != 0;
    }
}

bool NativePseudoTerminal::flushPendingOutput(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept
{
    bool processed = false;
    while (this->hasPendingOutput() and remaining_bytes > 0u) {
        const std::size_t available = m_pending_bytes - m_pending_offset;
        const std::size_t offer = std::min(available, remaining_bytes);
        const std::string_view chunk {std::span {m_read_buffer}.subspan(m_pending_offset, offer)};
        const std::size_t accepted = callbacks.emitOutput(chunk);
        const std::size_t consumed = std::min(offer, accepted);
        m_pending_offset += consumed;
        remaining_bytes -= consumed;
        if (consumed > 0u) { processed = true; }
        if (m_pending_offset >= m_pending_bytes) {
            m_pending_offset = 0u;
            m_pending_bytes = 0u;
        }
        if (accepted < offer) {
            // Backpressure stalled acceptance; stop reading and hold exit teardown until drained.
            remaining_bytes = 0u;
            break;
        }
    }
    return processed;
}

bool NativePseudoTerminal::drainMaster(const PtyCallbacks & callbacks, std::size_t & remaining_bytes) noexcept
{
    bool processed = this->flushPendingOutput(callbacks, remaining_bytes);
    if (this->hasPendingOutput() or not m_master_fd_uh or m_eof or remaining_bytes == 0u) { return processed; }

    while (remaining_bytes > 0u) {
        const std::size_t read_cap = std::min(m_read_buffer.size(), remaining_bytes);
        const ssize_t bytes_read = ::read(m_master_fd_uh.get(), m_read_buffer.data(), read_cap);
        if (bytes_read > 0) {
            m_pending_offset = 0u;
            m_pending_bytes = static_cast<std::size_t>(bytes_read);
            if (this->flushPendingOutput(callbacks, remaining_bytes)) { processed = true; }
            if (this->hasPendingOutput()) { break; }
            continue;
        }
        if (bytes_read < 0 and errno == EINTR) { continue; }
        if (bytes_read < 0 and (errno == EAGAIN or errno == EWOULDBLOCK)) { break; }
        m_eof = true;
        processed = true;
        break;
    }
    return processed;
}

bool NativePseudoTerminal::pollChildExit() noexcept
{
    if (m_child_pid <= 0 or m_pending_exit_status.has_value()) { return false; }
    int raw_status = 0;
    pid_t reaped = 0;
    while ((reaped = ::waitpid(m_child_pid, &raw_status, WNOHANG)) < 0 and errno == EINTR) {}
    if (reaped == m_child_pid) {
        m_pending_exit_status = decode_wait_status(raw_status);
        return true;
    }
    if (reaped < 0 and errno == ECHILD) {
        m_child_pid = -1;
        m_pending_exit_status = ExitStatus {};
        return true;
    }
    return false;
}

bool NativePseudoTerminal::finishPendingExit(const PtyCallbacks & callbacks, std::size_t & remaining_bytes, std::mutex & control_mutex, bool & reached_eof) noexcept
{
    if (not m_pending_exit_status.has_value() or m_exit_reported) { return false; }

    bool processed = false;
    if (remaining_bytes > 0u and (this->hasPendingOutput() or not m_eof)) {
        processed = this->drainMaster(callbacks, remaining_bytes);
    }
    if (this->hasPendingOutput()) { return processed; }
    if (not m_eof and remaining_bytes == 0u) { return processed; }

    {
        std::scoped_lock lock {control_mutex};
        m_master_fd_uh.reset();
        m_child_pid = -1;
    }
    m_eof = true;
    m_exit_reported = true;
    reached_eof = true;
    callbacks.emitExit(*m_pending_exit_status);
    return true;
}

nfds_t NativePseudoTerminal::collectPollFds(std::span<pollfd, k_max_poll_fds> poll_fds, bool include_wake, bool can_accept_output) const noexcept
{
    nfds_t count = 0;
    if (include_wake and m_wake_pipe.getReadFd() >= 0) { poll_fds[count++] = {.fd = m_wake_pipe.getReadFd(), .events = POLLIN, .revents = 0}; }
    if (can_accept_output and m_master_fd_uh and not m_eof) { poll_fds[count++] = {.fd = m_master_fd_uh.get(), .events = POLLIN, .revents = 0}; }
    return count;
}

} // namespace lcf::pty::details
