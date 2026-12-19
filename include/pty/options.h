#pragma once

#include <pty/config/defaults.h>
#include <pty/config/macros.h>
#include <pty/declarations/enums.h>
#include <pty/declarations/structs.h>
#include <pty/export.h>
#include <pty/utils/AnyWakeableRef.h>

#include <array>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

LCF_PTY_EXPORT
namespace lcf::pty {

class PseudoTerminalOptions
{
    using Self = PseudoTerminalOptions;
    static constexpr std::size_t k_wake_target_count = 2u;
public:
    constexpr ~PseudoTerminalOptions() noexcept = default;
    constexpr PseudoTerminalOptions() noexcept = default;
    constexpr PseudoTerminalOptions(const PseudoTerminalOptions &) = default;
    constexpr PseudoTerminalOptions(PseudoTerminalOptions &&) noexcept = default;
    constexpr PseudoTerminalOptions & operator=(const PseudoTerminalOptions &) = default;
    constexpr PseudoTerminalOptions & operator=(PseudoTerminalOptions &&) noexcept = default;
public:
    constexpr Self & setOutputBufferBytes(std::size_t bytes) noexcept { m_output_buffer_bytes = bytes; return *this; }
    constexpr Self & setInitialSize(TerminalSize size) noexcept { m_initial_size = size; return *this; }
    constexpr Self & setFlags(PseudoTerminalFlags flags) noexcept { m_flags = flags; return *this; }
    constexpr Self & addFlags(PseudoTerminalFlags flags) noexcept { m_flags |= flags; return *this; }
    constexpr Self & removeFlags(PseudoTerminalFlags flags) noexcept { m_flags &= ~flags; return *this; }
    constexpr Self & setWakeTarget(WakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept
    {
        if (const std::size_t index = std::to_underlying(wake_target_kind); index < m_wake_targets.size()) {
            m_wake_targets[index] = wake_target;
        }
        return *this;
    }
    constexpr Self & setMemoryResource(std::pmr::memory_resource & resource) noexcept { m_memory_resource_p = std::addressof(resource); return *this; }
    constexpr Self & clearMemoryResource() noexcept { m_memory_resource_p = nullptr; return *this; }
public:
    constexpr std::size_t getOutputBufferBytes() const noexcept { return m_output_buffer_bytes; }
    constexpr TerminalSize getInitialSize() const noexcept { return m_initial_size; }
    constexpr PseudoTerminalFlags getFlags() const noexcept { return m_flags; }
    constexpr utils::AnyWakeableRef getWakeTarget(WakeTargetKind wake_target_kind) const noexcept
    {
        if (const std::size_t index = std::to_underlying(wake_target_kind); index < m_wake_targets.size()) { return m_wake_targets[index]; }
        return {};
    }
    std::pmr::memory_resource & getMemoryResource() const noexcept
    {
        if (m_memory_resource_p) { return *m_memory_resource_p; }
        return *std::pmr::get_default_resource();
    }
private:
    std::size_t m_output_buffer_bytes = config::k_default_output_buffer_bytes;
    TerminalSize m_initial_size {.m_cols = config::k_default_cols, .m_rows = config::k_default_rows};
    PseudoTerminalFlags m_flags = config::k_default_pseudo_terminal_flags;
    std::array<utils::AnyWakeableRef, k_wake_target_count> m_wake_targets {};
    std::pmr::memory_resource * m_memory_resource_p = nullptr;
};

class SpawnOptions
{
    using Self = SpawnOptions;
public:
    constexpr ~SpawnOptions() noexcept = default;
    constexpr SpawnOptions() noexcept = default;
    constexpr SpawnOptions(const SpawnOptions &) = default;
    constexpr SpawnOptions(SpawnOptions &&) noexcept = default;
    constexpr SpawnOptions & operator=(const SpawnOptions &) = default;
    constexpr SpawnOptions & operator=(SpawnOptions &&) noexcept = default;
public:
    constexpr Self & setProgram(std::string_view program) { m_program.assign(program); return *this; }
    constexpr Self & addArg(std::string_view arg) { m_args.emplace_back(arg); return *this; }
    constexpr Self & setArgs(std::span<const std::string_view> args)
    {
        m_args.clear();
        m_args.reserve(args.size());
        for (const std::string_view arg : args) { m_args.emplace_back(arg); }
        return *this;
    }
    constexpr Self & clearArgs() noexcept { m_args.clear(); return *this; }
    constexpr Self & setWorkingDirectory(std::string_view working_directory) { m_working_directory.assign(working_directory); return *this; }
    constexpr Self & setEnvironment(std::string_view name, std::string_view value)
    {
        m_environment_entries.push_back(EnvironmentEntry {.m_name = std::string {name}, .m_value = std::string {value}});
        return *this;
    }
    constexpr Self & unsetEnvironment(std::string_view name)
    {
        m_environment_entries.push_back(EnvironmentEntry {.m_name = std::string {name}, .m_value = std::nullopt});
        return *this;
    }
    constexpr Self & clearEnvironmentEntries() noexcept { m_environment_entries.clear(); return *this; }
    constexpr Self & setFlags(SpawnFlags flags) noexcept { m_flags = flags; return *this; }
    constexpr Self & addFlags(SpawnFlags flags) noexcept { m_flags |= flags; return *this; }
    constexpr Self & removeFlags(SpawnFlags flags) noexcept { m_flags &= ~flags; return *this; }
    constexpr Self & setSize(TerminalSize size) noexcept { m_size = size; return *this; }
public:
    constexpr std::string_view getProgram() const noexcept { return m_program; }
    constexpr std::span<const std::string> getArgs() const noexcept { return m_args; }
    constexpr std::string_view getWorkingDirectory() const noexcept { return m_working_directory; }
    constexpr std::span<const EnvironmentEntry> getEnvironmentEntries() const noexcept { return m_environment_entries; }
    constexpr SpawnFlags getFlags() const noexcept { return m_flags; }
    constexpr std::optional<TerminalSize> getSize() const noexcept { return m_size; }
private:
    std::string m_program {};
    std::vector<std::string> m_args {};
    std::string m_working_directory {};
    std::vector<EnvironmentEntry> m_environment_entries {};
    SpawnFlags m_flags = config::k_default_spawn_flags;
    std::optional<TerminalSize> m_size {};
};

LCF_PTY_API SpawnOptions make_shell_command_options(std::string_view command_line, std::string_view working_directory = {});

} // namespace lcf::pty
