#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
    #include <pty/error.h>
    #include <pty/utils/handle.h>
    #include <pty/utils/storage.h>
#endif

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory_resource>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

namespace pty = lcf::pty;

namespace {

struct AtomicWakeTarget
{
    void wake() noexcept { m_count.fetch_add(1u, std::memory_order_relaxed); }

    std::atomic<std::size_t> m_count {0u};
};

struct TrackingHandleTraits
{
    static constexpr int invalid() noexcept { return -1; }
    static constexpr bool is_valid(int value) noexcept { return value >= 0; }
    void destroy(int value) noexcept { if (m_destroyed_p) { *m_destroyed_p = value; } }

    int * m_destroyed_p = nullptr;
};

struct TrackingSharedObject
{
    void retain() noexcept { ++m_ref_count; }
    void release() noexcept { --m_ref_count; }

    int m_ref_count = 1;
};

static_assert(pty::wakeable_c<AtomicWakeTarget>);
static_assert(pty::utils::enum_flags_c<pty::PseudoTerminalFlags>);
static_assert(pty::utils::enum_flags_c<pty::SpawnFlags>);
static_assert(pty::utils::handle_c<int>);
static_assert(pty::utils::unique_handle_traits_c<int, TrackingHandleTraits>);
static_assert(pty::utils::shared_handle_traits_c<TrackingSharedObject *, pty::utils::shared_handle_traits<TrackingSharedObject *>>);
static_assert(not pty::utils::unique_handle_traits_c<int, pty::utils::unique_handle_traits<int>>);

static_assert(pty::TerminalSize {} == pty::TerminalSize {0u, 0u});
static_assert(pty::TerminalSize {}.isEmpty());
static_assert(not pty::TerminalSize {}.isValid());
static_assert(pty::PseudoTerminalOptions {}.getInitialSize() == pty::TerminalSize {pty::config::k_default_cols, pty::config::k_default_rows});
static_assert(pty::PseudoTerminalOptions {}.getInitialSize().isValid());

consteval bool verify_constexpr_options_and_flags()
{
    using pty::PseudoTerminalFlags;
    using pty::SpawnFlags;

    pty::PseudoTerminalOptions pty_opts {};
    pty_opts.setFlags(PseudoTerminalFlags::eNoTerminateOnClose);
    if (not pty::utils::has_flags(pty_opts.getFlags(), PseudoTerminalFlags::eNoTerminateOnClose)) { return false; }
    pty_opts.removeFlags(PseudoTerminalFlags::eNoTerminateOnClose);
    if (pty_opts.getFlags() != PseudoTerminalFlags::eNone) { return false; }
    pty_opts.addFlags(PseudoTerminalFlags::eNoTerminateOnClose);
    if (not pty::utils::has_flags(pty_opts.getFlags(), PseudoTerminalFlags::eNoTerminateOnClose)) { return false; }
    pty_opts.clearMemoryResource();

    pty::SpawnOptions spawn_opts {};
    constexpr std::array<std::string_view, 2> k_args {{"-c", "echo ok"}};
    spawn_opts.setProgram("/bin/sh").setArgs(k_args).addArg("--extra").setWorkingDirectory("/tmp");
    spawn_opts.setEnvironment("A", "1").unsetEnvironment("B");
    spawn_opts.setFlags(SpawnFlags::eClearEnvironment);
    if (not pty::utils::has_flags(spawn_opts.getFlags(), SpawnFlags::eClearEnvironment)) { return false; }
    spawn_opts.removeFlags(SpawnFlags::eClearEnvironment);
    spawn_opts.addFlags(SpawnFlags::eClearEnvironment);
    spawn_opts.setSize({100u, 40u});
    if (spawn_opts.getProgram() != "/bin/sh") { return false; }
    if (spawn_opts.getArgs().size() != 3u) { return false; }
    if (spawn_opts.getWorkingDirectory() != "/tmp") { return false; }
    if (spawn_opts.getEnvironmentEntries().size() != 2u) { return false; }
    if (spawn_opts.getSize() != pty::TerminalSize {100u, 40u}) { return false; }
    spawn_opts.clearArgs().clearEnvironmentEntries();
    if (not spawn_opts.getArgs().empty() or not spawn_opts.getEnvironmentEntries().empty()) { return false; }

    constexpr pty::StorageRequirements a = pty::utils::storage_requirements_of<std::uint32_t>(2u);
    constexpr pty::StorageRequirements b = pty::utils::storage_requirements_of<std::uint64_t>(1u);
    constexpr pty::StorageRequirements combined = a + b;
    if (combined.getSizeBytes() != 16u or combined.getAlignment() != alignof(std::uint64_t)) { return false; }

    const PseudoTerminalFlags combined_flags = PseudoTerminalFlags::eNone | PseudoTerminalFlags::eNoTerminateOnClose;
    return pty::utils::has_any_flags(combined_flags, PseudoTerminalFlags::eNoTerminateOnClose)
        and (pty::utils::operators::operator&(combined_flags, PseudoTerminalFlags::eNoTerminateOnClose) == PseudoTerminalFlags::eNoTerminateOnClose);
}

static_assert(verify_constexpr_options_and_flags());

std::string strip_ansi_sequences(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    std::size_t i = 0u;
    while (i < input.size()) {
        if (input[i] != '\x1B') {
            out.push_back(input[i++]);
            continue;
        }
        ++i;
        if (i >= input.size()) { break; }
        if (input[i] == '[') {
            ++i;
            while (i < input.size()) {
                const auto ch = static_cast<unsigned char>(input[i++]);
                if (ch >= 0x40u and ch <= 0x7Eu) { break; }
            }
        } else if (input[i] == ']') {
            ++i;
            while (i < input.size()) {
                if (input[i] == '\x07') { ++i; break; }
                if (input[i] == '\x1B' and i + 1u < input.size() and input[i + 1u] == '\\') { i += 2u; break; }
                ++i;
            }
        } else {
            ++i;
        }
    }
    return out;
}

std::string run_until_exit_buffered(pty::PseudoTerminal & terminal, std::chrono::milliseconds timeout = std::chrono::milliseconds(5000))
{
    const auto deadline = pty::PseudoTerminal::clock_t::now() + timeout;
    std::string output;
    std::array<char, 512> chunk {};
    while (terminal.getSnapshot().isRunning() and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        while (const std::size_t n = terminal.readOutput(chunk)) { output.append(chunk.data(), n); }
        if (terminal.getSnapshot().isRunning() and terminal.canWait()) { (void)terminal.waitUntil(deadline); }
    }
    terminal.drainReadyIo();
    while (const std::size_t n = terminal.readOutput(chunk)) { output.append(chunk.data(), n); }
    return output;
}

void exercise_empty_terminal(pty::PseudoTerminal & terminal)
{
    EXPECT_FALSE(static_cast<bool>(terminal));
    EXPECT_EQ(terminal.spawn(pty::SpawnOptions {}), pty::errc::invalid_argument);
    terminal.close();
    EXPECT_EQ(terminal.write("ignored"), pty::errc::not_running);
    EXPECT_EQ(terminal.writeLine("ignored"), pty::errc::not_running);
    EXPECT_EQ(terminal.sendSignal(pty::ControlSignal::eKill), pty::errc::not_running);
    EXPECT_EQ(terminal.resize({80u, 24u}), pty::errc::not_running);
    std::array<char, 16> buffer {};
    EXPECT_EQ(terminal.readOutput(buffer), 0u);
    EXPECT_FALSE(terminal.drainReadyIo());
    EXPECT_EQ(terminal.wait(), pty::errc::not_running);
    EXPECT_EQ(terminal.waitUntil(pty::PseudoTerminal::clock_t::now()), pty::errc::not_running);
    EXPECT_FALSE(terminal.canWait());
    terminal.wake();
    terminal.requestStop();
    terminal.clearStopRequest();
    EXPECT_FALSE(terminal.isStopRequested());
    EXPECT_EQ(terminal.getFlags(), pty::PseudoTerminalFlags::eNone);
    terminal.addFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    terminal.removeFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    AtomicWakeTarget wake_target {};
    terminal.setWakeTarget(pty::WakeTargetKind::eOutput, wake_target);
    terminal.setOutputCallback({});
    terminal.setExitCallback({});
    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
    EXPECT_EQ(snap, pty::PseudoTerminalSnapshot {});
    EXPECT_EQ(snap.getSize(), (pty::TerminalSize {0u, 0u}));
    EXPECT_FALSE(snap.getSize().isValid());
}

} // namespace

TEST(PseudoTerminalApi, DefaultAndMovedFromInstancesAreNullSafe)
{
    pty::PseudoTerminal empty_terminal {};
    exercise_empty_terminal(empty_terminal);

    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal moved_to = std::move(*expected_terminal);
    EXPECT_TRUE(static_cast<bool>(moved_to));
    exercise_empty_terminal(*expected_terminal);
}

TEST(PseudoTerminalApi, ErrorCategoryAndUnifiedHandles)
{
    const std::error_code ec = pty::make_error_code(pty::errc::not_running);
    EXPECT_EQ(&ec.category(), &pty::error_category());
    EXPECT_STREQ(pty::error_category().name(), "lcf.pty");
    EXPECT_FALSE(ec.message().empty());

    int destroyed_value = -1;
    {
        pty::utils::UniqueHandle<int, TrackingHandleTraits> owner_uh {pty::utils::adopt_handle, 7, TrackingHandleTraits {&destroyed_value}};
        EXPECT_TRUE(owner_uh.isValid());
        const auto borrowed_bh = owner_uh.borrow();
        EXPECT_EQ(borrowed_bh.get(), 7);
        EXPECT_EQ(borrowed_bh, owner_uh);
        auto write_out = [](int * out_p) { *out_p = 42; };
        write_out(pty::utils::adopt_out(owner_uh));
        EXPECT_EQ(destroyed_value, 7);
        EXPECT_EQ(owner_uh.get(), 42);
    }
    EXPECT_EQ(destroyed_value, 42);

    TrackingSharedObject shared_obj {};
    {
        auto first_sh = pty::utils::SharedHandle<TrackingSharedObject *>::adopt(&shared_obj);
        EXPECT_EQ(shared_obj.m_ref_count, 1);
        auto second_sh = first_sh;
        EXPECT_EQ(shared_obj.m_ref_count, 2);
        EXPECT_EQ(first_sh.borrow(), second_sh);
    }
    EXPECT_EQ(shared_obj.m_ref_count, 0);
}

TEST(PseudoTerminalApi, OptionsHelpersAndOutOfRangeWakeTarget)
{
    std::pmr::monotonic_buffer_resource arena {};
    AtomicWakeTarget target {};
    pty::PseudoTerminalOptions options {};
    options.setMemoryResource(arena).clearMemoryResource();
    options.setFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    EXPECT_EQ(options.getFlags(), pty::PseudoTerminalFlags::eNoTerminateOnClose);
    options.removeFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    EXPECT_EQ(options.getFlags(), pty::PseudoTerminalFlags::eNone);
    options.setWakeTarget(static_cast<pty::WakeTargetKind>(99u), target);
    EXPECT_EQ(options.getWakeTarget(static_cast<pty::WakeTargetKind>(99u)), pty::utils::AnyWakeableRef {});

    const pty::EnvironmentEntry set_entry {.m_name = "KEY", .m_value = std::string {"VAL"}};
    const pty::EnvironmentEntry unset_entry {.m_name = "OLD", .m_value = std::nullopt};
    EXPECT_EQ(set_entry.getName(), "KEY");
    EXPECT_EQ(set_entry.getValue(), std::optional<std::string_view> {"VAL"});
    EXPECT_FALSE(set_entry.isUnset());
    EXPECT_EQ(unset_entry.getName(), "OLD");
    EXPECT_FALSE(unset_entry.getValue().has_value());
    EXPECT_TRUE(unset_entry.isUnset());
    EXPECT_NE(set_entry, unset_entry);

    auto expected_terminal = pty::make_pseudo_terminal(options);
    ASSERT_TRUE(expected_terminal.has_value());
    expected_terminal->setWakeTarget(static_cast<pty::WakeTargetKind>(99u), target);
    expected_terminal->wake();
    EXPECT_EQ(target.m_count.load(std::memory_order_relaxed), 0u);

    EXPECT_EQ(expected_terminal->spawn(pty::SpawnOptions {}), pty::errc::invalid_argument);
    EXPECT_EQ(expected_terminal->spawn(pty::SpawnOptions {}.setProgram("cmd").setSize({0u, 10u})), pty::errc::invalid_argument);
    EXPECT_EQ(expected_terminal->spawn(pty::SpawnOptions {}.setProgram("cmd").setFlags(static_cast<pty::SpawnFlags>(0x80u))), pty::errc::invalid_argument);
}

TEST(PseudoTerminalApi, ValidatesOptionsAndFitsPmrBudget)
{
    EXPECT_FALSE(pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setOutputBufferBytes(0u)).has_value());
    EXPECT_FALSE(pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setInitialSize({0u, 24u})).has_value());
    EXPECT_FALSE(pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setInitialSize({80u, 0u})).has_value());

    pty::PseudoTerminalOptions options;
    options.setOutputBufferBytes(1024u).setInitialSize({90u, 25u});
    const pty::StorageRequirements req = pty::utils::storage_requirements_of<const pty::PseudoTerminal>(options);
    ASSERT_FALSE(req.isEmpty());

    std::vector<std::byte> arena_storage(req.getSizeBytes() + req.getAlignment());
    std::pmr::monotonic_buffer_resource arena {arena_storage.data(), arena_storage.size(), std::pmr::null_memory_resource()};
    options.setMemoryResource(arena);

    auto expected_terminal = pty::make_pseudo_terminal(options);
    ASSERT_TRUE(expected_terminal.has_value()) << expected_terminal.error().message();
    const pty::PseudoTerminalSnapshot snap = expected_terminal->getSnapshot();
    EXPECT_EQ(snap.getSize(), (pty::TerminalSize {90u, 25u}));
    EXPECT_FALSE(snap.isRunning());
    EXPECT_EQ(snap.getState(), pty::PseudoTerminalState::eIdle);
    EXPECT_EQ(expected_terminal->write("ignored"), pty::errc::not_running);
    EXPECT_EQ(expected_terminal->resize({100u, 30u}), pty::errc::not_running);
    EXPECT_EQ(expected_terminal->resize({0u, 30u}), pty::errc::invalid_argument);
    EXPECT_EQ(expected_terminal->spawn(pty::SpawnOptions {}), pty::errc::invalid_argument);
}

TEST(PseudoTerminalApi, SpawnCapturesBufferedOutputAndSignalsWakeTargets)
{
    AtomicWakeTarget output_wake {};
    AtomicWakeTarget exit_wake {};

    pty::PseudoTerminalOptions options;
    options.setInitialSize({80u, 24u}).setWakeTarget(pty::WakeTargetKind::eOutput, output_wake).setWakeTarget(pty::WakeTargetKind::eExit, exit_wake);

    auto expected_terminal = pty::make_pseudo_terminal(pty::make_shell_command_options("echo LCF_PTY_TOKEN_12345"), options);
    ASSERT_TRUE(expected_terminal.has_value()) << expected_terminal.error().message();
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    EXPECT_NE(terminal.getSnapshot().getProcessId(), 0u);
    const std::string raw = run_until_exit_buffered(terminal);
    const std::string plain = strip_ansi_sequences(raw);

    EXPECT_NE(plain.find("LCF_PTY_TOKEN_12345"), std::string::npos) << "raw=" << raw;
    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
    ASSERT_TRUE(snap.getExitStatus().has_value());
    EXPECT_EQ(snap.getExitStatus()->getCode(), 0);
    EXPECT_TRUE(snap.getExitStatus()->exitedNormally());
    EXPECT_GT(output_wake.m_count.load(std::memory_order_relaxed), 0u);
    EXPECT_GT(exit_wake.m_count.load(std::memory_order_relaxed), 0u);
    EXPECT_EQ(snap.getState(), pty::PseudoTerminalState::eExited);
    EXPECT_TRUE(snap.isEof());
    EXPECT_GT(snap.getTotalBytesRead(), 0u);
}

TEST(PseudoTerminalApi, OutputCallbackAndNonZeroExitCode)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    std::mutex mutex;
    std::string streamed;
    std::optional<pty::ExitStatus> callback_status;
    std::atomic<bool> exited {false};
    // Force heap-allocated std::function state to exercise SharedHandle callback invocation cleanly.
    std::array<std::uint64_t, 8> padding {{1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u}};

    terminal.setOutputCallback([&, padding](std::string_view chunk) {
        (void)padding;
        std::scoped_lock lock {mutex};
        streamed.append(chunk);
    });
    terminal.setExitCallback([&](pty::ExitStatus status) {
        std::scoped_lock lock {mutex};
        callback_status = status;
        exited.store(true, std::memory_order_release);
    });

#if defined(_WIN32)
    const auto spawn_opts = pty::make_shell_command_options("echo LCF_EXIT_CHECK && exit /b 42");
#else
    const auto spawn_opts = pty::make_shell_command_options("echo LCF_EXIT_CHECK; exit 42");
#endif
    ASSERT_EQ(terminal.spawn(spawn_opts), std::error_code {});

    const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
    while (not exited.load(std::memory_order_acquire) and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        if (not exited.load(std::memory_order_acquire) and terminal.canWait()) { (void)terminal.waitUntil(deadline); }
    }
    terminal.drainReadyIo();

    ASSERT_TRUE(exited.load(std::memory_order_acquire));
    ASSERT_TRUE(callback_status.has_value());
    EXPECT_EQ(callback_status->getCode(), 42);
    EXPECT_EQ(terminal.getSnapshot().getBufferedOutputBytes(), 0u);

    std::scoped_lock lock {mutex};
    EXPECT_NE(strip_ansi_sequences(streamed).find("LCF_EXIT_CHECK"), std::string::npos);
}

TEST(PseudoTerminalApi, ReentrantCallbackReplacementIsSafe)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    std::atomic<std::size_t> callback_calls {0u};
    std::atomic<bool> exited {false};
    terminal.setOutputCallback([&](std::string_view) {
        callback_calls.fetch_add(1u, std::memory_order_relaxed);
        terminal.setOutputCallback([&](std::string_view) {
            callback_calls.fetch_add(1u, std::memory_order_relaxed);
        });
    });
    terminal.setExitCallback([&](pty::ExitStatus) { exited.store(true, std::memory_order_release); });

    ASSERT_EQ(terminal.spawn(pty::make_shell_command_options("echo LCF_REENTRANT_OK")), std::error_code {});
    const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
    while (not exited.load(std::memory_order_acquire) and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        if (not exited.load(std::memory_order_acquire) and terminal.canWait()) { (void)terminal.waitUntil(deadline); }
    }
    terminal.drainReadyIo();
    EXPECT_TRUE(exited.load(std::memory_order_acquire));
    EXPECT_GT(callback_calls.load(std::memory_order_relaxed), 0u);
}

TEST(PseudoTerminalApi, EnvironmentOverridesAndWorkingDirectory)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    const auto temp_dir = std::filesystem::temp_directory_path();
#if defined(_WIN32)
    pty::SpawnOptions opts = pty::make_shell_command_options("echo ENV=%LCF_CUSTOM_VAR% && cd", temp_dir.string());
#else
    pty::SpawnOptions opts = pty::make_shell_command_options("echo ENV=$LCF_CUSTOM_VAR && pwd", temp_dir.string());
#endif
    opts.setEnvironment("LCF_CUSTOM_VAR", "HELLO_PTY_ENV");

    ASSERT_EQ(terminal.spawn(opts), std::error_code {});
    const std::string plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(plain.find("ENV=HELLO_PTY_ENV"), std::string::npos) << plain;
    const auto exit_status = terminal.getSnapshot().getExitStatus();
    ASSERT_TRUE(exit_status.has_value());
    EXPECT_EQ(exit_status->getCode(), 0);
}

TEST(PseudoTerminalApi, InteractiveWriteResizeAndCleanExit)
{
    auto expected_terminal = pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setInitialSize({80u, 24u}));
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    pty::SpawnOptions opts;
#if defined(_WIN32)
    opts.setProgram("cmd.exe").addArg("/d").addArg("/k");
#else
    opts.setProgram("/bin/sh");
#endif
    ASSERT_EQ(terminal.spawn(opts), std::error_code {});
    EXPECT_TRUE(terminal.getSnapshot().isRunning());
    EXPECT_EQ(terminal.spawn(opts), pty::errc::already_running);

    ASSERT_EQ(terminal.resize({110u, 32u}), std::error_code {});
    EXPECT_EQ(terminal.getSnapshot().getSize(), (pty::TerminalSize {110u, 32u}));

    ASSERT_EQ(terminal.writeLine("echo LCF_INTERACTIVE_OK"), std::error_code {});
    ASSERT_EQ(terminal.writeLine("exit 0"), std::error_code {});

    const std::string plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(plain.find("LCF_INTERACTIVE_OK"), std::string::npos) << plain;
    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
    ASSERT_TRUE(snap.getExitStatus().has_value());
    EXPECT_EQ(snap.getExitStatus()->getCode(), 0);
    EXPECT_GT(snap.getTotalBytesWritten(), 0u);
}

TEST(PseudoTerminalApi, SmallOutputBufferAppliesBackpressureWithoutDataLoss)
{
    auto expected_terminal = pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setOutputBufferBytes(64u));
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

#if defined(_WIN32)
    const auto opts = pty::make_shell_command_options("for /L %i in (1,1,20) do @echo LINE_%i_ABCDEFGHIJKLMNOPQRSTUVWXYZ");
#else
    const auto opts = pty::make_shell_command_options("i=1; while [ $i -le 20 ]; do echo LINE_${i}_ABCDEFGHIJKLMNOPQRSTUVWXYZ; i=$((i+1)); done");
#endif
    ASSERT_EQ(terminal.spawn(opts), std::error_code {});

    const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
    std::string output;
    std::array<char, 24> small_chunk {};
    while (terminal.getSnapshot().isRunning() and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        const std::size_t n = terminal.readOutput(small_chunk);
        if (n > 0u) {
            output.append(small_chunk.data(), n);
            continue;
        }
        if (terminal.getSnapshot().isRunning() and terminal.canWait()) { (void)terminal.waitUntil(deadline); }
    }
    terminal.drainReadyIo();
    while (const std::size_t n = terminal.readOutput(small_chunk)) { output.append(small_chunk.data(), n); }

    const std::string plain = strip_ansi_sequences(output);
    EXPECT_NE(plain.find("LINE_1_ABCDEFGHIJKLMNOPQRSTUVWXYZ"), std::string::npos) << plain;
    EXPECT_NE(plain.find("LINE_20_ABCDEFGHIJKLMNOPQRSTUVWXYZ"), std::string::npos) << plain;
    const auto exit_status = terminal.getSnapshot().getExitStatus();
    ASSERT_TRUE(exit_status.has_value());
    EXPECT_EQ(exit_status->getCode(), 0);
}

TEST(PseudoTerminalApi, SignalKillAndRespawn)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

#if defined(_WIN32)
    const auto long_cmd = pty::make_shell_command_options("ping -n 30 127.0.0.1 >nul");
#else
    const auto long_cmd = pty::make_shell_command_options("sleep 30");
#endif
    ASSERT_EQ(terminal.spawn(long_cmd), std::error_code {});
    EXPECT_TRUE(terminal.getSnapshot().isRunning());

    ASSERT_EQ(terminal.sendSignal(pty::ControlSignal::eKill), std::error_code {});
    (void)run_until_exit_buffered(terminal, std::chrono::milliseconds(3000));
    EXPECT_FALSE(terminal.getSnapshot().isRunning());
    EXPECT_TRUE(terminal.getSnapshot().getExitStatus().has_value());

    // Respawn on the same PseudoTerminal instance after previous child exited.
    ASSERT_EQ(terminal.spawn(pty::make_shell_command_options("echo LCF_RESPAWN_OK")), std::error_code {});
    const std::string plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(plain.find("LCF_RESPAWN_OK"), std::string::npos) << plain;
    const auto exit_status = terminal.getSnapshot().getExitStatus();
    ASSERT_TRUE(exit_status.has_value());
    EXPECT_EQ(exit_status->getCode(), 0);
}

TEST(PseudoTerminalApi, CloseTerminatesRunningChildWithoutHanging)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

#if defined(_WIN32)
    const auto long_cmd = pty::make_shell_command_options("ping -n 30 127.0.0.1 >nul");
#else
    const auto long_cmd = pty::make_shell_command_options("sleep 30");
#endif
    ASSERT_EQ(terminal.spawn(long_cmd), std::error_code {});
    EXPECT_TRUE(terminal.getSnapshot().isRunning());

    const auto start = pty::PseudoTerminal::clock_t::now();
    terminal.close();
    const auto elapsed = pty::PseudoTerminal::clock_t::now() - start;
    EXPECT_LT(elapsed, std::chrono::seconds(3));
    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
    EXPECT_FALSE(snap.isRunning());
    EXPECT_EQ(snap.getState(), pty::PseudoTerminalState::eIdle);
}

TEST(PseudoTerminalApi, WakeAndRequestStopUnblockWait)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    std::atomic<bool> returned {false};
    std::thread waiter([&] {
        (void)terminal.waitUntil(pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5));
        returned.store(true, std::memory_order_release);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    terminal.wake();
    waiter.join();
    EXPECT_TRUE(returned.load(std::memory_order_acquire));

    terminal.requestStop();
    EXPECT_TRUE(terminal.isStopRequested());
    EXPECT_FALSE(terminal.canWait());
    terminal.clearStopRequest();
    EXPECT_FALSE(terminal.isStopRequested());
}

TEST(PseudoTerminalApi, InterruptSignalAndUnsetEnvironment)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);
    EXPECT_TRUE(static_cast<bool>(terminal));

    // Verify unsetEnvironment removes an injected variable while keeping overrides.
#if defined(_WIN32)
    pty::SpawnOptions env_opts = pty::make_shell_command_options("echo A=[%LCF_KEEP%] B=[%LCF_DROP%]");
#else
    pty::SpawnOptions env_opts = pty::make_shell_command_options("echo A=[$LCF_KEEP] B=[$LCF_DROP]");
#endif
    env_opts.setEnvironment("LCF_KEEP", "YES").setEnvironment("LCF_DROP", "NO").unsetEnvironment("LCF_DROP");
    ASSERT_EQ(terminal.spawn(env_opts), std::error_code {});
    const std::string env_plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(env_plain.find("A=[YES]"), std::string::npos) << env_plain;
    EXPECT_EQ(env_plain.find("B=[NO]"), std::string::npos) << env_plain;

    // Verify ControlSignal::eInterrupt (Ctrl+C) interrupts a long-running child process.
#if defined(_WIN32)
    const auto wait_opts = pty::SpawnOptions {}.setProgram("ping.exe").addArg("-n").addArg("30").addArg("127.0.0.1");
#else
    const auto wait_opts = pty::SpawnOptions {}.setProgram("/bin/sleep").addArg("30");
#endif
    ASSERT_EQ(terminal.spawn(wait_opts), std::error_code {});
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    ASSERT_EQ(terminal.sendSignal(pty::ControlSignal::eInterrupt), std::error_code {});
    (void)run_until_exit_buffered(terminal, std::chrono::milliseconds(3000));
    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
    EXPECT_FALSE(snap.isRunning());
    ASSERT_TRUE(snap.getExitStatus().has_value());
    EXPECT_NE(snap.getExitStatus()->getCode(), 0);
}

TEST(PseudoTerminalApi, ClearEnvironmentFlagsAndMoveAssignOverRunning)
{
#if defined(_WIN32)
    ASSERT_EQ(_putenv_s("LCF_PTY_CLEAR_ENV_SENTINEL", "LEAKED"), 0);
    pty::SpawnOptions clear_opts = pty::make_shell_command_options("echo S=[%LCF_PTY_CLEAR_ENV_SENTINEL%] K=[%LCF_KEEP%]");
#else
    ASSERT_EQ(::setenv("LCF_PTY_CLEAR_ENV_SENTINEL", "LEAKED", 1), 0);
    pty::SpawnOptions clear_opts = pty::make_shell_command_options("echo S=[$LCF_PTY_CLEAR_ENV_SENTINEL] K=[$LCF_KEEP]");
#endif
    clear_opts.setFlags(pty::SpawnFlags::eClearEnvironment).setEnvironment("LCF_KEEP", "PRESENT");

    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    EXPECT_EQ(terminal.getFlags(), pty::PseudoTerminalFlags::eNone);
    terminal.addFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    EXPECT_EQ(terminal.getFlags(), pty::PseudoTerminalFlags::eNoTerminateOnClose);
    terminal.removeFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    EXPECT_EQ(terminal.getFlags(), pty::PseudoTerminalFlags::eNone);

    ASSERT_EQ(terminal.spawn(clear_opts), std::error_code {});
    const std::string plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(plain.find("K=[PRESENT]"), std::string::npos) << plain;
    EXPECT_EQ(plain.find("S=[LEAKED]"), std::string::npos) << plain;
#if defined(_WIN32)
    (void)_putenv_s("LCF_PTY_CLEAR_ENV_SENTINEL", "");
#else
    (void)::unsetenv("LCF_PTY_CLEAR_ENV_SENTINEL");
#endif

    // Verify close() with eNoTerminateOnClose returns cleanly without killing wait window.
#if defined(_WIN32)
    const auto short_wait = pty::make_shell_command_options("ping -n 2 127.0.0.1 >nul");
#else
    const auto short_wait = pty::make_shell_command_options("sleep 1");
#endif
    terminal.addFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);
    ASSERT_EQ(terminal.spawn(short_wait), std::error_code {});
    const auto close_start = pty::PseudoTerminal::clock_t::now();
    terminal.close();
    EXPECT_LT(pty::PseudoTerminal::clock_t::now() - close_start, std::chrono::milliseconds(500));
    EXPECT_EQ(terminal.getSnapshot().getState(), pty::PseudoTerminalState::eIdle);
    terminal.removeFlags(pty::PseudoTerminalFlags::eNoTerminateOnClose);

    // Move-assign onto a running PseudoTerminal must tear down the old child safely.
#if defined(_WIN32)
    const auto long_cmd = pty::make_shell_command_options("ping -n 30 127.0.0.1 >nul");
#else
    const auto long_cmd = pty::make_shell_command_options("sleep 30");
#endif
    ASSERT_EQ(terminal.spawn(long_cmd), std::error_code {});
    EXPECT_TRUE(terminal.getSnapshot().isRunning());
    auto replacement = pty::make_pseudo_terminal();
    ASSERT_TRUE(replacement.has_value());
    const auto move_start = pty::PseudoTerminal::clock_t::now();
    terminal = std::move(*replacement);
    EXPECT_LT(pty::PseudoTerminal::clock_t::now() - move_start, std::chrono::seconds(3));
    EXPECT_EQ(terminal.getSnapshot().getState(), pty::PseudoTerminalState::eIdle);
}

TEST(PseudoTerminalApi, ConcurrentCallbackToggleAndWakePreservesOutput)
{
    auto expected_terminal = pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setOutputBufferBytes(64u));
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    std::mutex output_mutex;
    std::string combined;
    std::atomic<bool> done_toggling {false};

    std::thread toggler([&] {
        bool use_callback = true;
        while (not done_toggling.load(std::memory_order_acquire)) {
            if (use_callback) {
                terminal.setOutputCallback([&](std::string_view chunk) {
                    // Drain any previously buffered bytes first so pull/push transitions preserve FIFO order.
                    std::array<char, 64> pending {};
                    std::scoped_lock lock {output_mutex};
                    while (const std::size_t n = terminal.readOutput(pending)) { combined.append(pending.data(), n); }
                    combined.append(chunk);
                });
            } else {
                terminal.setOutputCallback({});
            }
            use_callback = not use_callback;
            terminal.wake();
            std::this_thread::yield();
        }
    });

#if defined(_WIN32)
    const auto opts = pty::make_shell_command_options("for /L %i in (1,1,40) do @echo TOGGLE_%i_0123456789ABCDEF");
#else
    const auto opts = pty::make_shell_command_options("i=1; while [ $i -le 40 ]; do echo TOGGLE_${i}_0123456789ABCDEF; i=$((i+1)); done");
#endif
    ASSERT_EQ(terminal.spawn(opts), std::error_code {});

    const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
    std::array<char, 24> chunk {};
    while (terminal.getSnapshot().isRunning() and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        while (const std::size_t n = terminal.readOutput(chunk)) {
            std::scoped_lock lock {output_mutex};
            combined.append(chunk.data(), n);
        }
        if (terminal.getSnapshot().isRunning() and terminal.canWait()) { (void)terminal.waitUntil(deadline); }
    }
    terminal.drainReadyIo();
    while (const std::size_t n = terminal.readOutput(chunk)) {
        std::scoped_lock lock {output_mutex};
        combined.append(chunk.data(), n);
    }

    done_toggling.store(true, std::memory_order_release);
    toggler.join();

    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
    std::scoped_lock lock {output_mutex};
    const std::string plain = strip_ansi_sequences(combined);
    EXPECT_EQ(combined.size(), snap.getTotalBytesRead());
    EXPECT_NE(plain.find("TOGGLE_1_0123456789ABCDEF"), std::string::npos) << plain;
    EXPECT_NE(plain.find("TOGGLE_40_0123456789ABCDEF"), std::string::npos) << plain;
    ASSERT_TRUE(snap.getExitStatus().has_value());
    EXPECT_EQ(snap.getExitStatus()->getCode(), 0);
}

#if !defined(_WIN32)
TEST(PseudoTerminalApi, PosixDrainDoesNotBlockWhenSlaveClosesBeforeChildExit)
{
    auto expected_terminal = pty::make_pseudo_terminal();
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    ASSERT_EQ(terminal.spawn(pty::make_shell_command_options("exec </dev/null >/dev/null 2>&1; sleep 1")), std::error_code {});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    const auto start = pty::PseudoTerminal::clock_t::now();
    (void)terminal.drainReadyIo();
    EXPECT_LT(pty::PseudoTerminal::clock_t::now() - start, std::chrono::milliseconds(300));
    terminal.close();
}
#endif
