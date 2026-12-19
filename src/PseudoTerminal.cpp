#include <pty/PseudoTerminal.h>
#include <pty/error.h>
#include <pty/utils/storage.h>

#include "internal/ByteRing.h"
#include "internal/PseudoTerminalImpl.h"
#include "platform/PseudoTerminalBackend.h"

#include <exception>
#include <memory>
#include <memory_resource>
#include <utility>

namespace lcf::pty::utils {

void unique_handle_traits<pty::details::PseudoTerminalImpl *>::destroy(pty::details::PseudoTerminalImpl * impl_p) noexcept
{
    std::pmr::polymorphic_allocator<pty::details::PseudoTerminalImpl> allocator {std::addressof(impl_p->getMemoryResource())};
    allocator.delete_object(impl_p);
}

namespace details {

StorageRequirements pseudo_terminal_storage_requirements(const PseudoTerminalOptions & options) noexcept
{
    if (not pty::details::has_valid_options(options)) { return {}; }
    return storage_requirements_of<pty::details::PseudoTerminalImpl>() + pty::details::ByteRing::storage_requirements(options.getOutputBufferBytes());
}

} // namespace details

} // namespace lcf::pty::utils

namespace lcf::pty {

std::error_code PseudoTerminal::spawn(const SpawnOptions & options) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::invalid_argument); }
    return m_impl_uh->spawn(options);
}

void PseudoTerminal::close() noexcept
{
    if (m_impl_uh) { m_impl_uh->close(); }
}

std::error_code PseudoTerminal::write(std::string_view utf8_bytes) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::not_running); }
    return m_impl_uh->write(utf8_bytes);
}

std::error_code PseudoTerminal::writeLine(std::string_view utf8_line) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::not_running); }
    return m_impl_uh->writeLine(utf8_line);
}

std::error_code PseudoTerminal::sendSignal(ControlSignal signal) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::not_running); }
    return m_impl_uh->sendSignal(signal);
}

std::error_code PseudoTerminal::resize(TerminalSize size) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::not_running); }
    return m_impl_uh->resize(size);
}

std::size_t PseudoTerminal::readOutput(std::span<char> dest) noexcept
{
    if (not m_impl_uh) { return 0u; }
    return m_impl_uh->readOutput(dest);
}

bool PseudoTerminal::drainReadyIo() noexcept
{
    if (not m_impl_uh) { return false; }
    return m_impl_uh->drainReadyIo();
}

std::error_code PseudoTerminal::wait() noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::not_running); }
    return m_impl_uh->wait();
}

std::error_code PseudoTerminal::waitUntil(clock_t::time_point deadline) noexcept
{
    if (not m_impl_uh) { return make_error_code(errc::not_running); }
    return m_impl_uh->waitUntil(deadline);
}

bool PseudoTerminal::canWait() const noexcept
{
    if (not m_impl_uh) { return false; }
    return m_impl_uh->canWait();
}

void PseudoTerminal::wake() noexcept
{
    if (m_impl_uh) { m_impl_uh->wake(); }
}

void PseudoTerminal::requestStop() noexcept
{
    if (m_impl_uh) { m_impl_uh->requestStop(); }
}

void PseudoTerminal::clearStopRequest() noexcept
{
    if (m_impl_uh) { m_impl_uh->clearStopRequest(); }
}

bool PseudoTerminal::isStopRequested() const noexcept
{
    if (not m_impl_uh) { return false; }
    return m_impl_uh->isStopRequested();
}

PseudoTerminalFlags PseudoTerminal::getFlags() const noexcept
{
    if (not m_impl_uh) { return PseudoTerminalFlags::eNone; }
    return m_impl_uh->getFlags();
}

void PseudoTerminal::addFlags(PseudoTerminalFlags flags) noexcept
{
    if (m_impl_uh) { m_impl_uh->addFlags(flags); }
}

void PseudoTerminal::removeFlags(PseudoTerminalFlags flags) noexcept
{
    if (m_impl_uh) { m_impl_uh->removeFlags(flags); }
}

void PseudoTerminal::setWakeTarget(WakeTargetKind wake_target_kind, utils::AnyWakeableRef wake_target) noexcept
{
    if (m_impl_uh) { m_impl_uh->setWakeTarget(wake_target_kind, wake_target); }
}

void PseudoTerminal::setOutputCallback(output_callback_t callback) noexcept
{
    if (m_impl_uh) { m_impl_uh->setOutputCallback(std::move(callback)); }
}

void PseudoTerminal::setExitCallback(exit_callback_t callback) noexcept
{
    if (m_impl_uh) { m_impl_uh->setExitCallback(std::move(callback)); }
}

PseudoTerminalSnapshot PseudoTerminal::getSnapshot() const noexcept
{
    if (not m_impl_uh) { return {}; }
    return m_impl_uh->getSnapshot();
}

SpawnOptions make_shell_command_options(std::string_view command_line, std::string_view working_directory)
{
    SpawnOptions options {};
    details::configure_shell_command(options, command_line);
    if (not working_directory.empty()) { options.setWorkingDirectory(working_directory); }
    return options;
}

std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(const PseudoTerminalOptions & options) noexcept
{
    if (not details::has_valid_options(options)) { return std::unexpected(make_error_code(errc::invalid_argument)); }
    auto & resource = options.getMemoryResource();
    try {
        std::pmr::polymorphic_allocator<details::PseudoTerminalImpl> allocator {std::addressof(resource)};
        utils::UniqueHandle<details::PseudoTerminalImpl *> impl_uh {allocator.new_object<details::PseudoTerminalImpl>(resource, options)};
        return PseudoTerminal {std::move(impl_uh)};
    } catch (const std::exception &) {
        return std::unexpected(make_error_code(errc::allocation_failed));
    }
}

std::expected<PseudoTerminal, std::error_code> make_pseudo_terminal(const SpawnOptions & spawn_options, const PseudoTerminalOptions & options) noexcept
{
    auto expected_terminal = make_pseudo_terminal(options);
    if (not expected_terminal) { return expected_terminal; }
    if (const std::error_code ec = expected_terminal->spawn(spawn_options)) { return std::unexpected(ec); }
    return expected_terminal;
}

} // namespace lcf::pty
