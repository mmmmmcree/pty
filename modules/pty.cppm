module;

#include <pty/PseudoTerminal.h>
#include <pty/error.h>
#include <pty/utils/handle.h>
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

// Error handling
using lcf::pty::errc;
using lcf::pty::error_category;
using lcf::pty::make_error_code;

// Public enum flag ADL operators
using lcf::pty::pty_enum_flags_c;
using lcf::pty::operator|;
using lcf::pty::operator&;
using lcf::pty::operator^;
using lcf::pty::operator~;
using lcf::pty::operator|=;
using lcf::pty::operator&=;
using lcf::pty::operator^=;

// Enumerations
using lcf::pty::PseudoTerminalFlags;
using lcf::pty::SpawnFlags;
using lcf::pty::WakeTargetKind;
using lcf::pty::PseudoTerminalState;
using lcf::pty::ControlSignal;

// Value structs
using lcf::pty::TerminalSize;
using lcf::pty::ExitStatus;
using lcf::pty::EnvironmentEntry;
using lcf::pty::PseudoTerminalSnapshot;
using lcf::pty::StorageRequirements;

// Concepts
using lcf::pty::wakeable_c;

// Utilities
namespace utils {
using lcf::pty::utils::is_enum_flags_v;
using lcf::pty::utils::enum_flags_c;
using lcf::pty::utils::bit_or;
using lcf::pty::utils::bit_and;
using lcf::pty::utils::bit_xor;
using lcf::pty::utils::bit_not;
using lcf::pty::utils::has_flags;
using lcf::pty::utils::has_any_flags;

namespace operators {
using lcf::pty::utils::operators::operator|;
using lcf::pty::utils::operators::operator&;
using lcf::pty::utils::operators::operator^;
using lcf::pty::utils::operators::operator~;
using lcf::pty::utils::operators::operator|=;
using lcf::pty::utils::operators::operator&=;
using lcf::pty::utils::operators::operator^=;
} // namespace operators

using lcf::pty::utils::storage_requirements_of;

using lcf::pty::utils::adopt_handle_t;
using lcf::pty::utils::retain_handle_t;
using lcf::pty::utils::adopt_handle;
using lcf::pty::utils::retain_handle;
using lcf::pty::utils::handle_c;
using lcf::pty::utils::handle_traits;
using lcf::pty::utils::handle_traits_c;
using lcf::pty::utils::unique_handle_traits;
using lcf::pty::utils::unique_handle_traits_c;
using lcf::pty::utils::shared_handle_traits;
using lcf::pty::utils::shared_handle_traits_c;
using lcf::pty::utils::BorrowedHandle;
using lcf::pty::utils::UniqueHandle;
using lcf::pty::utils::SharedHandle;
using lcf::pty::utils::is_borrowed_handle_v;
using lcf::pty::utils::is_unique_handle_v;
using lcf::pty::utils::is_shared_handle_v;
using lcf::pty::utils::handle_wrapper_c;
using lcf::pty::utils::owning_handle_wrapper_c;
using lcf::pty::utils::operator==;
using lcf::pty::utils::operator<=>;
using lcf::pty::utils::OutHandleProxy;
using lcf::pty::utils::adopt_out_t;
using lcf::pty::utils::adopt_out;

using lcf::pty::utils::AnyWakeableRef;
} // namespace utils

// Options & primary types
using lcf::pty::PseudoTerminalOptions;
using lcf::pty::SpawnOptions;
using lcf::pty::make_shell_command_options;
using lcf::pty::PseudoTerminal;
using lcf::pty::make_pseudo_terminal;

} // namespace lcf::pty
