# lcf::pty

零第三方依赖的 C++23 无头伪终端（Windows ConPTY / POSIX PTY）核心库（`LCFPty::pty`，模块 `lcf.pty`），用于启动并托管交互式子进程，并可无缝接入外部事件循环。

## 核心特性

- **零外部依赖、零内部线程**：纯 C++23 + 极简私有 OS API（Win32 ConPTY + Overlapped 命名管道 + `WaitForMultipleObjects`；POSIX `posix_openpt` + `poll` 与 `eventfd`/自管道）。核心库不依赖任何窗口、渲染或终端网格实现。
- **外部驱动 I/O 与唤醒协议**：提供 `drainReadyIo()`、`wait()`、`waitUntil(deadline)`、`canWait()`、`wake()`（满足 `wakeable_c<PseudoTerminal>`）、`requestStop()`、`clearStopRequest()`、`setWakeTarget()`、`getSnapshot()`，与 `lcf::console` 保持一致的外部事件驱动模型。
- **流式回调与带背压的 PMR 环形输出缓冲**：既可通过 `setOutputCallback()` 零拷贝直推原始字节流，也可通过 `readOutput()` 从固定容量的 PMR 环形缓冲区拉取数据（缓冲区满时自动背压，不丢字节），并支持 `storage_requirements_of<PseudoTerminal>(options)` 预算。
- **完整的伪终端与进程控制**：支持窗口尺寸协商（`resize`）、工作目录、环境变量覆盖/清理、交互式输入（`write` / `writeLine`）、终端控制信号（`ControlSignal::eInterrupt` / `eEof` / `eSuspend` / `eTerminate` / `eKill`）、退出状态回报以及同一 `PseudoTerminal` 实例的关闭与复用。
- **跨平台 Shell 辅助**：提供 `make_shell_command_options(command_line, working_directory)`（Windows 使用 `cmd.exe /d /s /c`，POSIX 使用 `/bin/sh -c`）。

## 构建与测试

```bash
cmake --preset clang -DLCF_PTY_USE_MODULES=ON
cmake --build build/clang --config Debug --target pty pty_examples pty_sandbox
cmake --build build/clang --config Debug --target pty_verify_run
```
