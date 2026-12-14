#pragma once

#include <pty/config/macros.h>
#include <pty/declarations/structs.h>
#include <pty/export.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

LCF_PTY_EXPORT
namespace lcf::pty {

class PseudoTerminal;
class PseudoTerminalOptions;

constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept { return left += right; }

template <typename Value>
requires std::is_object_v<Value> and (not std::same_as<std::remove_cv_t<Value>, PseudoTerminal>)
constexpr StorageRequirements storage_requirements_of(std::size_t count = 1) noexcept
{
    if (not count) { return {}; }
    if (count > SIZE_MAX / sizeof(Value)) { return {SIZE_MAX, alignof(Value)}; }
    return {sizeof(Value) * count, alignof(Value)};
}

template <typename Target>
requires std::same_as<Target, PseudoTerminal>
StorageRequirements storage_requirements_of(const PseudoTerminalOptions & options) noexcept;

template <>
LCF_PTY_API StorageRequirements storage_requirements_of<PseudoTerminal>(const PseudoTerminalOptions & options) noexcept;

namespace details {

constexpr StorageRequirements container_overhead(std::size_t count) noexcept
{
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
    // MSVC allocates a two-pointer iterator proxy per container, even when empty.
    return storage_requirements_of<void *>(2u * count);
#else
    (void)count;
    return {};
#endif
}

} // namespace details

} // namespace lcf::pty
