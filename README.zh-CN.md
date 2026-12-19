# lcf::pty

零第三方依赖的 C++23 无头伪终端（Windows ConPTY / POSIX PTY）核心库（`LCFPty::pty`，模块 `lcf.pty`），用于启动并托管交互式子进程，并可无缝接入外部事件循环。

## 核心特性

- **零外部依赖、零内部线程**：纯 C++23 + 极简私有 OS API（Win32 ConPTY + Overlapped 命名管道 + `WaitForMultipleObjects`；POSIX `posix_openpt` + `poll` 与 `eventfd`/自管道）。核心库不依赖任何窗口、渲染或终端网格实现。
- **外部驱动 I/O 与唤醒协议**：提供 `drainReadyIo()`、`wait()`、`waitUntil(deadline)`、`canWait()`、`wake()`（满足 `wakeable_c<PseudoTerminal>`）、`requestStop()`、`clearStopRequest()`、`setWakeTarget()`、`getSnapshot()`，与 `lcf::win` / `lcf::console` 保持一致的外部事件驱动模型。
- **流式回调与带背压的 PMR 环形输出缓冲**：既可通过 `setOutputCallback()`（基于 `utils::SharedHandle` 引用计数槽，无逐块 `std::function` 拷贝）直推原始字节流，也可通过 `readOutput()` 从固定容量的 PMR 环形缓冲区拉取数据（缓冲区满时自动背压，不丢字节），并支持 `utils::storage_requirements_of<PseudoTerminal>(options)` 预算。
- **完整的伪终端与进程控制**：支持窗口尺寸协商（`resize`；默认 `TerminalSize{}` 为 `{0, 0}` / 空，`PseudoTerminalOptions` 默认 `80x24`）、工作目录、环境变量覆盖/清理、交互式输入（`write` / `writeLine`）、终端控制信号（`ControlSignal::eInterrupt` / `eEof` / `eSuspend` / `eTerminate` / `eKill`）、退出状态回报以及同一 `PseudoTerminal` 实例的关闭与复用。
- **跨平台 Shell 辅助与统一句柄工具**：提供 `make_shell_command_options(command_line, working_directory)`（Windows 使用 `cmd.exe /d /s /c`，POSIX 使用 `/bin/sh -c`），以及 `lcf::pty::utils` 下的 `BorrowedHandle` / `UniqueHandle` / `SharedHandle` / `adopt_out`、`AnyWakeableRef`、`enum_flags.h` 与 `storage.h`；默认构造与移动后对象对全部方法均空安全。
- **快照一致性**：运行状态、退出状态、PID、尺寸与缓冲字节数统一通过 `getSnapshot()` 获取；`isStopRequested()` 与 `getFlags()` 保持无锁原子读取。错误类别统一为 `error_category()`。

## 构建与测试

```bash
cmake --preset clang -DLCF_PTY_USE_MODULES=ON
cmake --build build/clang --config Debug --target pty pty_examples pty_sandbox
cmake --build build/clang --config Debug --target pty_verify_run
```
