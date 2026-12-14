#include <pty/PseudoTerminal.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <format>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace pty = lcf::pty;

namespace {

struct WakeCounter
{
    void wake() noexcept { m_count.fetch_add(1u, std::memory_order_relaxed); }

    std::atomic<std::size_t> m_count {0u};
};

static_assert(pty::wakeable_c<WakeCounter>);

} // namespace

int main()
{
    WakeCounter output_wake {};
    WakeCounter exit_wake {};

    pty::PseudoTerminalOptions options;
    options
        .setInitialSize({100u, 30u})
        .setWakeTarget(pty::WakeTargetKind::eOutput, output_wake)
        .setWakeTarget(pty::WakeTargetKind::eExit, exit_wake);

    auto expected_terminal = pty::make_pseudo_terminal(options);
    if (not expected_terminal) {
        std::cerr << std::format("make_pseudo_terminal failed: {}\n", expected_terminal.error().message());
        return 1;
    }
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    std::mutex output_mutex;
    std::string captured;
    std::atomic<bool> exited {false};

    terminal.setOutputCallback([&](std::string_view chunk) {
        std::scoped_lock lock {output_mutex};
        captured.append(chunk);
    });
    terminal.setExitCallback([&](pty::ExitStatus status) {
        exited.store(true, std::memory_order_release);
        std::cout << std::format("[child exited: code={}, signal={}]\n", status.getCode(), status.getSignal());
    });

    pty::SpawnOptions spawn_options = pty::make_shell_command_options("echo Hello from lcf::pty!");
    spawn_options.setEnvironment("LCF_PTY_DEMO", "active");
    if (const auto ec = terminal.spawn(spawn_options)) {
        std::cerr << std::format("spawn failed: {}\n", ec.message());
        return 1;
    }

    std::thread io_driver([&terminal, &exited] {
        const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
        while (not terminal.isStopRequested() and not exited.load(std::memory_order_acquire) and
            pty::PseudoTerminal::clock_t::now() < deadline) {
            terminal.drainReadyIo();
            if (not exited.load(std::memory_order_acquire) and terminal.canWait()) {
                (void)terminal.waitUntil(deadline);
            }
        }
        terminal.drainReadyIo();
    });

    io_driver.join();

    const pty::PseudoTerminalSnapshot snapshot = terminal.getSnapshot();
    std::cout << std::format(
        "Captured {} bytes (output wakes={}, exit wakes={}, size={}x{}):\n",
        snapshot.getTotalBytesRead(),
        output_wake.m_count.load(std::memory_order_relaxed),
        exit_wake.m_count.load(std::memory_order_relaxed),
        snapshot.getSize().getCols(),
        snapshot.getSize().getRows());
    {
        std::scoped_lock lock {output_mutex};
        std::cout << captured << '\n';
    }
    return exited.load(std::memory_order_acquire) ? 0 : 1;
}
