#include <pty/PseudoTerminal.h>

#include <array>
#include <chrono>
#include <iostream>
#include <string>

namespace pty = lcf::pty;

int main()
{
    auto expected_terminal = pty::make_pseudo_terminal();
    if (not expected_terminal) {
        std::cerr << "make_pseudo_terminal failed: " << expected_terminal.error().message() << '\n';
        return 1;
    }
    pty::PseudoTerminal terminal = std::move(*expected_terminal);

    const auto spawn_opts = pty::make_shell_command_options("echo lcf::pty sandbox ok");
    if (const auto ec = terminal.spawn(spawn_opts)) {
        std::cerr << "spawn failed: " << ec.message() << '\n';
        return 1;
    }

    const auto deadline = pty::PseudoTerminal::clock_t::now() + std::chrono::seconds(5);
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

    std::cout << output;
    if (const auto status = terminal.tryGetExitStatus()) {
        std::cout << "\n[exit code: " << status->getCode() << "]\n";
    }
    return 0;
}
