#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
    #include <pty/error.h>
    #include <pty/utils/storage.h>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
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

static_assert(pty::wakeable_c<AtomicWakeTarget>);
static_assert(pty::enum_flags_c<pty::PseudoTerminalFlags>);
static_assert(pty::enum_flags_c<pty::SpawnFlags>);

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

std::string run_until_exit_buffered(
    pty::PseudoTerminal & terminal,
    std::chrono::milliseconds timeout = std::chrono::milliseconds(5000))
{
    const auto deadline = pty::PseudoTerminal::clock_t::now() + timeout;
    std::string output;
    std::array<char, 512> chunk {};
    while (terminal.isRunning() and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        while (const std::size_t n = terminal.readOutput(chunk)) {
            output.append(chunk.data(), n);
        }
        if (terminal.isRunning() and terminal.canWait()) {
            (void)terminal.waitUntil(deadline);
        }
    }
    terminal.drainReadyIo();
    while (const std::size_t n = terminal.readOutput(chunk)) {
        output.append(chunk.data(), n);
    }
    return output;
}

} // namespace

TEST(PseudoTerminalApi, ValidatesOptionsAndFitsPmrBudget)
{
    EXPECT_FALSE(pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setOutputBufferBytes(0u)).has_value());
    EXPECT_FALSE(pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setInitialSize({0u, 24u})).has_value());
    EXPECT_FALSE(pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setInitialSize({80u, 0u})).has_value());

    pty::PseudoTerminalOptions options;
    options.setOutputBufferBytes(1024u).setInitialSize({90u, 25u});
    const pty::StorageRequirements req = pty::storage_requirements_of<pty::PseudoTerminal>(options);
    ASSERT_FALSE(req.isEmpty());

    std::vector<std::byte> arena_storage(req.getSizeBytes() + req.getAlignment());
    std::pmr::monotonic_buffer_resource arena {
        arena_storage.data(), arena_storage.size(), std::pmr::null_memory_resource()};
    options.setMemoryResource(arena);

    auto expected_terminal = pty::make_pseudo_terminal(options);
    ASSERT_TRUE(expected_terminal.has_value()) << expected_terminal.error().message();
    EXPECT_EQ(expected_terminal->getSize(), (pty::TerminalSize {90u, 25u}));
    EXPECT_FALSE(expected_terminal->isRunning());
    EXPECT_EQ(expected_terminal->getSnapshot().getState(), pty::PseudoTerminalState::eIdle);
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
    options
        .setInitialSize({80u, 24u})
        .setWakeTarget(pty::WakeTargetKind::eOutput, output_wake)
        .setWakeTarget(pty::WakeTargetKind::eExit, exit_wake);

    auto expected_terminal = pty::make_pseudo_terminal(
        pty::make_shell_command_options("echo LCF_PTY_TOKEN_12345"), options);
    ASSERT_TRUE(expected_terminal.has_value()) << expected_terminal.error().message();
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    EXPECT_NE(terminal.getProcessId(), 0u);
    const std::string raw = run_until_exit_buffered(terminal);
    const std::string plain = strip_ansi_sequences(raw);

    EXPECT_NE(plain.find("LCF_PTY_TOKEN_12345"), std::string::npos) << "raw=" << raw;
    ASSERT_TRUE(terminal.tryGetExitStatus().has_value());
    EXPECT_EQ(terminal.tryGetExitStatus()->getCode(), 0);
    EXPECT_TRUE(terminal.tryGetExitStatus()->exitedNormally());
    EXPECT_GT(output_wake.m_count.load(std::memory_order_relaxed), 0u);
    EXPECT_GT(exit_wake.m_count.load(std::memory_order_relaxed), 0u);

    const pty::PseudoTerminalSnapshot snap = terminal.getSnapshot();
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

    terminal.setOutputCallback([&](std::string_view chunk) {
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
        if (not exited.load(std::memory_order_acquire) and terminal.canWait()) {
            (void)terminal.waitUntil(deadline);
        }
    }
    terminal.drainReadyIo();

    ASSERT_TRUE(exited.load(std::memory_order_acquire));
    ASSERT_TRUE(callback_status.has_value());
    EXPECT_EQ(callback_status->getCode(), 42);
    EXPECT_EQ(terminal.getBufferedOutputBytes(), 0u);

    std::scoped_lock lock {mutex};
    EXPECT_NE(strip_ansi_sequences(streamed).find("LCF_EXIT_CHECK"), std::string::npos);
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
    ASSERT_TRUE(terminal.tryGetExitStatus().has_value());
    EXPECT_EQ(terminal.tryGetExitStatus()->getCode(), 0);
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
    EXPECT_TRUE(terminal.isRunning());
    EXPECT_EQ(terminal.spawn(opts), pty::errc::already_running);

    ASSERT_EQ(terminal.resize({110u, 32u}), std::error_code {});
    EXPECT_EQ(terminal.getSize(), (pty::TerminalSize {110u, 32u}));

    ASSERT_EQ(terminal.writeLine("echo LCF_INTERACTIVE_OK"), std::error_code {});
    ASSERT_EQ(terminal.writeLine("exit 0"), std::error_code {});

    const std::string plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(plain.find("LCF_INTERACTIVE_OK"), std::string::npos) << plain;
    ASSERT_TRUE(terminal.tryGetExitStatus().has_value());
    EXPECT_EQ(terminal.tryGetExitStatus()->getCode(), 0);
    EXPECT_GT(terminal.getSnapshot().getTotalBytesWritten(), 0u);
}

TEST(PseudoTerminalApi, SmallOutputBufferAppliesBackpressureWithoutDataLoss)
{
    auto expected_terminal = pty::make_pseudo_terminal(pty::PseudoTerminalOptions {}.setOutputBufferBytes(64u));
    ASSERT_TRUE(expected_terminal.has_value());
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

#if defined(_WIN32)
    const auto opts = pty::make_shell_command_options(
        "for /L %i in (1,1,20) do @echo LINE_%i_ABCDEFGHIJKLMNOPQRSTUVWXYZ");
#else
    const auto opts = pty::make_shell_command_options(
        "i=1; while [ $i -le 20 ]; do echo LINE_${i}_ABCDEFGHIJKLMNOPQRSTUVWXYZ; i=$((i+1)); done");
#endif
    ASSERT_EQ(terminal.spawn(opts), std::error_code {});

    const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
    std::string output;
    std::array<char, 24> small_chunk {};
    while (terminal.isRunning() and pty::PseudoTerminal::clock_t::now() < deadline) {
        terminal.drainReadyIo();
        const std::size_t n = terminal.readOutput(small_chunk);
        if (n > 0u) {
            output.append(small_chunk.data(), n);
            continue;
        }
        if (terminal.isRunning() and terminal.canWait()) {
            (void)terminal.waitUntil(deadline);
        }
    }
    terminal.drainReadyIo();
    while (const std::size_t n = terminal.readOutput(small_chunk)) {
        output.append(small_chunk.data(), n);
    }

    const std::string plain = strip_ansi_sequences(output);
    EXPECT_NE(plain.find("LINE_1_ABCDEFGHIJKLMNOPQRSTUVWXYZ"), std::string::npos) << plain;
    EXPECT_NE(plain.find("LINE_20_ABCDEFGHIJKLMNOPQRSTUVWXYZ"), std::string::npos) << plain;
    ASSERT_TRUE(terminal.tryGetExitStatus().has_value());
    EXPECT_EQ(terminal.tryGetExitStatus()->getCode(), 0);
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
    EXPECT_TRUE(terminal.isRunning());

    ASSERT_EQ(terminal.sendSignal(pty::ControlSignal::eKill), std::error_code {});
    (void)run_until_exit_buffered(terminal, std::chrono::milliseconds(3000));
    EXPECT_FALSE(terminal.isRunning());
    EXPECT_TRUE(terminal.tryGetExitStatus().has_value());

    // Respawn on the same PseudoTerminal instance after previous child exited.
    ASSERT_EQ(terminal.spawn(pty::make_shell_command_options("echo LCF_RESPAWN_OK")), std::error_code {});
    const std::string plain = strip_ansi_sequences(run_until_exit_buffered(terminal));
    EXPECT_NE(plain.find("LCF_RESPAWN_OK"), std::string::npos) << plain;
    ASSERT_TRUE(terminal.tryGetExitStatus().has_value());
    EXPECT_EQ(terminal.tryGetExitStatus()->getCode(), 0);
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
    EXPECT_TRUE(terminal.isRunning());

    const auto start = pty::PseudoTerminal::clock_t::now();
    terminal.close();
    const auto elapsed = pty::PseudoTerminal::clock_t::now() - start;
    EXPECT_LT(elapsed, std::chrono::seconds(3));
    EXPECT_FALSE(terminal.isRunning());
    EXPECT_EQ(terminal.getSnapshot().getState(), pty::PseudoTerminalState::eIdle);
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
    env_opts
        .setEnvironment("LCF_KEEP", "YES")
        .setEnvironment("LCF_DROP", "NO")
        .unsetEnvironment("LCF_DROP");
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
    EXPECT_FALSE(terminal.isRunning());
    ASSERT_TRUE(terminal.tryGetExitStatus().has_value());
    EXPECT_NE(terminal.tryGetExitStatus()->getCode(), 0);
}
