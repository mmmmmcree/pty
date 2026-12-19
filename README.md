# lcf::pty

Zero-third-party-dependency C++23 headless pseudo-terminal (ConPTY / POSIX PTY) library (`LCFPty::pty`, module `lcf.pty`) for spawning and driving interactive child processes with external event-loop integration.

## Features

- **Zero external dependencies, zero internal threads**: Pure C++23 + minimal private OS APIs (Win32 ConPTY + Overlapped Named Pipes + `WaitForMultipleObjects`, POSIX `posix_openpt` + `poll` with `eventfd` when detected by CMake or a self-pipe otherwise). No windowing, rendering, or terminal-grid dependencies in the core library.
- **Externally driven I/O draining & wake interface**: Exposes `drainReadyIo()`, `wait()`, `waitUntil(deadline)`, `canWait()`, `wake()` (`wakeable_c<PseudoTerminal>`), `requestStop()`, `clearStopRequest()`, `setWakeTarget()`, and `getSnapshot()` so host threads or event loops drive PTY I/O without spawning internal threads.
- **Callback or backpressure-safe buffered output**: Consume raw UTF-8/VT output streams via `setOutputCallback()` (reference-counted `utils::SharedHandle` callback slot, no per-chunk `std::function` copies) or via `readOutput()` backed by a fixed-capacity PMR circular buffer (`ByteRing`) with automatic backpressure and exact `utils::storage_requirements_of<PseudoTerminal>(options)`.
- **Full process control & TTY semantics**: Supports `TerminalSize` negotiation (`resize`; default `TerminalSize{}` is `{0, 0}` / empty, while `PseudoTerminalOptions` defaults to `80x24`), custom working directories, environment variable overrides (`setEnvironment`, `unsetEnvironment`, `SpawnFlags::eClearEnvironment`), interactive input (`write`, `writeLine`), control signals (`ControlSignal::eInterrupt`, `eEof`, `eSuspend`, `eTerminate`, `eKill`), exit code / signal reporting, and clean session teardown or reuse.
- **Cross-platform shell convenience & null-safe handles**: Provides `make_shell_command_options(command_line, working_directory)` targeting `cmd.exe /d /s /c` on Windows and `/bin/sh -c` on POSIX, plus `lcf::pty::utils` unified handle wrappers (`BorrowedHandle`, `UniqueHandle`, `SharedHandle`, `adopt_out`), `AnyWakeableRef`, `enum_flags.h`, and `storage.h`. Default-constructed and moved-from `PseudoTerminal` instances are safely no-op / return appropriate `error_category()` codes.

## Resource and threading contracts

- Use `utils::storage_requirements_of<PseudoTerminal>(options)` for PMR construction budgeting. Transient OS spawn buffers and user callback registrations (`std::function` storage) may allocate independently.
- Read session state (`isRunning()`, `getExitStatus()`, `getProcessId()`, `getSize()`, `getBufferedOutputBytes()`) consistently through `getSnapshot()`. `isStopRequested()` and `getFlags()` remain direct lock-free atomic reads.
- Serialize `spawn`, `close`, `drainReadyIo`, `wait`, `waitUntil`, and destruction on one I/O owner. `write`, `writeLine`, `sendSignal`, `resize`, `readOutput`, `wake`, `requestStop`, `getSnapshot`, and callback registration are safe to invoke concurrently from other threads.
- Keep non-owning wake targets (`utils::AnyWakeableRef`) alive until all in-flight notifications finish or clear them before destruction.

## Build, Examples & Sandbox

```bash
cmake --preset clang -DLCF_PTY_USE_MODULES=ON
cmake --build build/clang --config Debug --target pty pty_examples pty_sandbox
cmake --build build/clang --config Debug --target pty_verify_run
```

- `sandbox/sandbox.cpp` registers `pty_sandbox` (`EXCLUDE_FROM_ALL`, built via `--target pty_sandbox`).
- `examples/basic/basic_main.cpp` registers `pty_example_basic` (zero-dependency headless pseudo-terminal example demonstrating external I/O driving, streaming output callbacks, wake counters, and exit status reporting).
