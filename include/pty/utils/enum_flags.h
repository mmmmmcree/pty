#pragma once

#include <pty/config/macros.h>

#include <type_traits>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

template <typename Enum>
inline constexpr bool is_enum_flags_v = false;

template <typename Enum>
concept enum_flags_c = std::is_enum_v<Enum> and is_enum_flags_v<Enum>;

template <enum_flags_c Enum>
constexpr Enum bit_or(Enum lhs, Enum rhs) noexcept
{ return static_cast<Enum>(std::to_underlying(lhs) | std::to_underlying(rhs)); }

template <enum_flags_c Enum>
constexpr Enum bit_and(Enum lhs, Enum rhs) noexcept
{ return static_cast<Enum>(std::to_underlying(lhs) & std::to_underlying(rhs)); }

template <enum_flags_c Enum>
constexpr Enum bit_xor(Enum lhs, Enum rhs) noexcept
{ return static_cast<Enum>(std::to_underlying(lhs) ^ std::to_underlying(rhs)); }

template <enum_flags_c Enum>
constexpr Enum bit_not(Enum value) noexcept
{ return static_cast<Enum>(~std::to_underlying(value)); }

template <enum_flags_c Enum>
constexpr bool has_flags(Enum value, Enum flags) noexcept
{ return (std::to_underlying(value) & std::to_underlying(flags)) == std::to_underlying(flags); }

template <enum_flags_c Enum>
constexpr bool has_any_flags(Enum value, Enum flags) noexcept
{ return (std::to_underlying(value) & std::to_underlying(flags)) != 0; }

namespace operators {

template <enum_flags_c Enum>
constexpr Enum operator|(Enum lhs, Enum rhs) noexcept { return bit_or(lhs, rhs); }

template <enum_flags_c Enum>
constexpr Enum operator&(Enum lhs, Enum rhs) noexcept { return bit_and(lhs, rhs); }

template <enum_flags_c Enum>
constexpr Enum operator^(Enum lhs, Enum rhs) noexcept { return bit_xor(lhs, rhs); }

template <enum_flags_c Enum>
constexpr Enum operator~(Enum value) noexcept { return bit_not(value); }

template <enum_flags_c Enum>
constexpr Enum & operator|=(Enum & lhs, Enum rhs) noexcept { return lhs = bit_or(lhs, rhs); }

template <enum_flags_c Enum>
constexpr Enum & operator&=(Enum & lhs, Enum rhs) noexcept { return lhs = bit_and(lhs, rhs); }

template <enum_flags_c Enum>
constexpr Enum & operator^=(Enum & lhs, Enum rhs) noexcept { return lhs = bit_xor(lhs, rhs); }

} // namespace operators

} // namespace lcf::pty::utils
