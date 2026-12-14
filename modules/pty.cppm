module;

#include <pty/PseudoTerminal.h>
#include <pty/error.h>
#include <pty/utils/storage.h>

export module lcf.pty;

export namespace lcf::pty {

namespace config {
using lcf::pty::config::k_default_output_buffer_bytes;
using lcf::pty::config::k_default_cols;
using lcf::pty::config::k_default_rows;
using lcf::pty::config::k_default_pseudo_terminal_flags;
using lcf::pty::config::k_default_spawn_flags;
} // namespace config

using lcf::pty::is_enum_flags_v;
using lcf::pty::enum_flags_c;
using lcf::pty::operator|;
using lcf::pty::operator&;
using lcf::pty::operator^;
using lcf::pty::operator~;
using lcf::pty::operator|=;
using lcf::pty::operator&=;
using lcf::pty::operator^=;
using lcf::pty::has_flags;
using lcf::pty::has_any_flags;

using lcf::pty::wakeable_c;
using lcf::pty::AnyWakeableRef;
using lcf::pty::unique_handle_traits_c;
using lcf::pty::UniqueHandle;

using lcf::pty::errc;
using lcf::pty::pty_category;
using lcf::pty::make_error_code;

using lcf::pty::PseudoTerminalFlags;
using lcf::pty::SpawnFlags;
using lcf::pty::WakeTargetKind;
using lcf::pty::PseudoTerminalState;
using lcf::pty::ControlSignal;

using lcf::pty::TerminalSize;
using lcf::pty::ExitStatus;
using lcf::pty::EnvironmentEntry;
using lcf::pty::PseudoTerminalSnapshot;
using lcf::pty::StorageRequirements;
using lcf::pty::storage_requirements_of;
using lcf::pty::operator+;

using lcf::pty::PseudoTerminalOptions;
using lcf::pty::SpawnOptions;
using lcf::pty::make_shell_command_options;
using lcf::pty::PseudoTerminal;
using lcf::pty::make_pseudo_terminal;

} // namespace lcf::pty
