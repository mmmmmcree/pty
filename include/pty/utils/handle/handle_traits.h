#pragma once

#include <pty/config/macros.h>

#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

template <typename Handle>
concept handle_c =
    std::is_object_v<Handle> and (not std::is_const_v<Handle>) and (not std::is_volatile_v<Handle>)
    and std::is_trivially_copyable_v<Handle> and std::equality_comparable<Handle>
    and requires(const Handle & lhs, const Handle & rhs) {
        { lhs == rhs } noexcept -> std::convertible_to<bool>;
        { lhs != rhs } noexcept -> std::convertible_to<bool>;
    };

namespace details {

template <typename Traits> concept has_handle_traits_type_c = requires { typename Traits::handle_traits_type; };
template <typename Traits> concept has_invalid_symbol_c = requires { &Traits::invalid; };
template <typename Traits> concept has_callable_invalid_c = requires { Traits::invalid(); };
template <typename Traits> concept has_is_valid_symbol_c = requires { &Traits::is_valid; };
template <typename Handle, typename Traits> concept has_callable_is_valid_c = requires(const Handle & handle) { Traits::is_valid(handle); };
template <typename Traits> concept has_is_dereferenceable_c = requires { Traits::is_dereferenceable; };
template <typename Traits> concept has_is_nullable_c = requires { Traits::is_nullable; };

template <typename Handle, typename Traits>
concept has_nothrow_invalid_c = requires { { Traits::invalid() } noexcept -> std::same_as<Handle>; };

template <typename Handle, typename Traits>
concept has_nothrow_is_valid_c = requires(const Handle & handle) { { Traits::is_valid(handle) } noexcept -> std::convertible_to<bool>; };

template <typename Traits>
concept has_valid_is_dereferenceable_c =
    not has_is_dereferenceable_c<Traits>
    or (std::convertible_to<decltype(Traits::is_dereferenceable), bool>
        and requires { typename std::bool_constant<static_cast<bool>(Traits::is_dereferenceable)>; });

template <typename Traits>
concept has_valid_is_nullable_c =
    not has_is_nullable_c<Traits>
    or (std::convertible_to<decltype(Traits::is_nullable), bool>
        and requires { typename std::bool_constant<static_cast<bool>(Traits::is_nullable)>; });

template <typename Handle>
inline constexpr bool is_dereferenceable_pointer_v =
    std::is_pointer_v<Handle> and (not std::is_void_v<std::remove_pointer_t<Handle>>) and (not std::is_function_v<std::remove_pointer_t<Handle>>);

template <typename Handle, typename Traits>
consteval bool check_dereferenceable_flag() noexcept
{
    if constexpr (has_is_dereferenceable_c<Traits>) {
        return (not static_cast<bool>(Traits::is_dereferenceable)) or is_dereferenceable_pointer_v<Handle>;
    } else {
        return true;
    }
}

template <typename Handle, typename Traits>
concept valid_optional_invalid_c = (not has_invalid_symbol_c<Traits> and not has_callable_invalid_c<Traits>) or has_nothrow_invalid_c<Handle, Traits>;

template <typename Handle, typename Traits>
concept valid_optional_is_valid_c =
    (not has_is_valid_symbol_c<Traits> and not has_callable_is_valid_c<Handle, Traits>) or has_nothrow_is_valid_c<Handle, Traits>;

template <typename Handle, typename Traits>
concept has_identity_override_c =
    has_invalid_symbol_c<Traits> or has_callable_invalid_c<Traits> or has_is_valid_symbol_c<Traits>
    or has_callable_is_valid_c<Handle, Traits> or has_is_dereferenceable_c<Traits> or has_is_nullable_c<Traits>;

template <typename Handle, typename Traits>
concept valid_owner_identity_overrides_c =
    not (has_handle_traits_type_c<Traits> and has_identity_override_c<Handle, Traits>)
    and valid_optional_invalid_c<Handle, Traits> and valid_optional_is_valid_c<Handle, Traits>
    and has_valid_is_dereferenceable_c<Traits> and has_valid_is_nullable_c<Traits>;

} // namespace details

// Layer 0: stateless identity traits for handle values (sentinel, validity, and pointer-like capabilities).
template <handle_c Handle>
struct handle_traits
{
    using handle_type = Handle;
    using handle_traits_type = handle_traits;

    static constexpr Handle invalid() noexcept requires std::is_pointer_v<Handle> or std::default_initializable<Handle>
    {
        if constexpr (std::is_pointer_v<Handle>) { return nullptr; }
        else { return Handle {}; }
    }

    static constexpr bool is_valid(const Handle & handle) noexcept requires details::has_nothrow_invalid_c<Handle, handle_traits>
    { return handle != invalid(); }
};

namespace details {

template <typename Traits, bool Enabled = has_is_dereferenceable_c<Traits> and has_valid_is_dereferenceable_c<Traits>>
struct projected_dereferenceable_mixin {};

template <typename Traits>
struct projected_dereferenceable_mixin<Traits, true> { static constexpr bool is_dereferenceable = static_cast<bool>(Traits::is_dereferenceable); };

template <typename Traits, bool Enabled = has_is_nullable_c<Traits> and has_valid_is_nullable_c<Traits>>
struct projected_nullable_mixin {};

template <typename Traits>
struct projected_nullable_mixin<Traits, true> { static constexpr bool is_nullable = static_cast<bool>(Traits::is_nullable); };

// Stateless identity projection so stateful owner traits never leak runtime state into BorrowedHandle.
template <typename Handle, typename OwnerTraits>
struct projected_handle_traits : projected_dereferenceable_mixin<OwnerTraits>, projected_nullable_mixin<OwnerTraits>
{
    using handle_type = Handle;
    using handle_traits_type = projected_handle_traits;

    static constexpr Handle invalid() noexcept
    requires has_nothrow_invalid_c<Handle, OwnerTraits> or has_nothrow_invalid_c<Handle, handle_traits<Handle>>
    {
        if constexpr (has_nothrow_invalid_c<Handle, OwnerTraits>) { return OwnerTraits::invalid(); }
        else { return handle_traits<Handle>::invalid(); }
    }

    static constexpr bool is_valid(const Handle & handle) noexcept
    requires has_nothrow_is_valid_c<Handle, OwnerTraits> or has_nothrow_invalid_c<Handle, projected_handle_traits>
    {
        if constexpr (has_nothrow_is_valid_c<Handle, OwnerTraits>) { return static_cast<bool>(OwnerTraits::is_valid(handle)); }
        else { return handle != invalid(); }
    }
};

template <typename Handle, typename OwnerTraits>
consteval auto resolve_handle_traits() noexcept
{
    if constexpr (has_handle_traits_type_c<OwnerTraits>) { return std::type_identity<typename OwnerTraits::handle_traits_type> {}; }
    else if constexpr (has_identity_override_c<Handle, OwnerTraits>) { return std::type_identity<projected_handle_traits<Handle, OwnerTraits>> {}; }
    else { return std::type_identity<handle_traits<Handle>> {}; }
}

template <typename Handle, typename OwnerTraits>
using resolve_handle_traits_t = typename decltype(resolve_handle_traits<Handle, OwnerTraits>())::type;

template <typename Handle, typename Traits>
consteval bool is_dereferenceable_handle() noexcept
{
    if constexpr (has_is_dereferenceable_c<Traits>) { return static_cast<bool>(Traits::is_dereferenceable); }
    else { return is_dereferenceable_pointer_v<Handle>; }
}

template <typename Handle, typename Traits>
concept dereferenceable_handle_c = is_dereferenceable_handle<Handle, Traits>();

template <typename Handle, typename Traits>
consteval bool is_nullable_handle() noexcept
{
    if constexpr (has_is_nullable_c<Traits>) { return static_cast<bool>(Traits::is_nullable); }
    else { return std::is_pointer_v<Handle> or std::constructible_from<Handle, std::nullptr_t>; }
}

template <typename Handle, typename Traits>
concept nullable_handle_c = is_nullable_handle<Handle, Traits>();

template <typename Handle, typename Traits>
constexpr bool is_valid_handle(const Handle & handle) noexcept
{
    if constexpr (has_nothrow_is_valid_c<Handle, Traits>) { return static_cast<bool>(Traits::is_valid(handle)); }
    else { return handle != Traits::invalid(); }
}

template <typename From, typename To>
concept safe_pointer_handle_conversion_c =
    std::is_pointer_v<From> and std::is_pointer_v<To> and std::convertible_to<From, To>
    and (std::same_as<std::remove_cv_t<std::remove_pointer_t<From>>, std::remove_cv_t<std::remove_pointer_t<To>>>
        or (not std::is_void_v<std::remove_pointer_t<To>>
            and std::derived_from<std::remove_cv_t<std::remove_pointer_t<From>>, std::remove_cv_t<std::remove_pointer_t<To>>>));

template <typename FromHandle, typename FromHandleTraits, typename ToHandle, typename ToHandleTraits>
concept compatible_borrowed_handle_c =
    (std::same_as<FromHandle, ToHandle> and std::same_as<FromHandleTraits, ToHandleTraits>)
    or (std::same_as<FromHandleTraits, handle_traits<FromHandle>> and std::same_as<ToHandleTraits, handle_traits<ToHandle>>
        and safe_pointer_handle_conversion_c<FromHandle, ToHandle>);

template <typename LhsHandle, typename LhsHandleTraits, typename RhsHandle, typename RhsHandleTraits>
concept compatible_handle_pair_c =
    (std::same_as<LhsHandle, RhsHandle> and std::same_as<LhsHandleTraits, RhsHandleTraits>)
    or (std::same_as<LhsHandleTraits, handle_traits<LhsHandle>> and std::same_as<RhsHandleTraits, handle_traits<RhsHandle>>
        and (safe_pointer_handle_conversion_c<LhsHandle, RhsHandle> or safe_pointer_handle_conversion_c<RhsHandle, LhsHandle>));

template <typename OtherHandle, typename OtherTraits, typename Handle, typename Traits, typename HandleTraits>
concept converting_owner_handle_c =
    (not std::same_as<OtherHandle, Handle> or not std::same_as<OtherTraits, Traits>)
    and safe_pointer_handle_conversion_c<OtherHandle, Handle>
    and std::same_as<resolve_handle_traits_t<OtherHandle, OtherTraits>, handle_traits<OtherHandle>>
    and std::same_as<HandleTraits, handle_traits<Handle>>;

template <typename Traits>
constexpr bool are_traits_equal(const Traits & lhs, const Traits & rhs) noexcept
{
    if constexpr (std::is_empty_v<Traits>) { return true; }
    else if constexpr (requires { { lhs == rhs } noexcept -> std::convertible_to<bool>; }) { return static_cast<bool>(lhs == rhs); }
    else { return false; }
}

} // namespace details

template <typename Handle, typename Traits>
concept handle_traits_c =
    handle_c<Handle> and std::is_empty_v<Traits> and details::has_nothrow_invalid_c<Handle, Traits>
    and details::valid_optional_is_valid_c<Handle, Traits> and details::has_valid_is_dereferenceable_c<Traits>
    and details::has_valid_is_nullable_c<Traits> and details::check_dereferenceable_flag<Handle, Traits>();

namespace details {

template <typename Handle, typename Traits>
concept owner_handle_traits_base_c =
    handle_c<Handle> and std::is_object_v<Traits> and (not std::is_const_v<Traits>) and (not std::is_volatile_v<Traits>)
    and std::is_nothrow_move_constructible_v<Traits> and std::is_nothrow_move_assignable_v<Traits>
    and std::is_nothrow_destructible_v<Traits> and std::is_nothrow_swappable_v<Traits>
    and valid_owner_identity_overrides_c<Handle, Traits> and handle_traits_c<Handle, resolve_handle_traits_t<Handle, Traits>>;

} // namespace details

// Layer 1: default unique-ownership traits (empty primary template so raw handles still require explicit traits;
// specialize for opaque Pimpl pointers to enable single-argument UniqueHandle<Impl *>).
template <handle_c Handle>
struct unique_handle_traits {};

// Layer 1: strict unique-ownership traits contract (stateless or stateful).
template <typename Handle, typename Traits>
concept unique_handle_traits_c =
    details::owner_handle_traits_base_c<Handle, Traits>
    and requires(Traits & traits, Handle handle) { { traits.destroy(handle) } noexcept -> std::same_as<void>; };

// Layer 2: default intrusive shared-ownership traits (supports incomplete Pimpl types via explicit specialization).
template <handle_c Handle>
struct shared_handle_traits;

template <typename T>
requires (not std::is_void_v<T>) and (not std::is_function_v<T>)
struct shared_handle_traits<T *>
{
    constexpr shared_handle_traits() noexcept = default;
    template <typename U>
    requires (not std::same_as<U, T>) and details::safe_pointer_handle_conversion_c<U *, T *>
        and (std::same_as<std::remove_cv_t<U>, std::remove_cv_t<T>> or std::has_virtual_destructor_v<std::remove_cv_t<T>>)
    constexpr shared_handle_traits(const shared_handle_traits<U *> &) noexcept {}

    static constexpr void retain(T * ptr) noexcept { ptr->retain(); }
    static constexpr void release(T * ptr) noexcept { ptr->release(); }
};

template <typename Handle, typename Traits>
concept shared_handle_traits_c =
    details::owner_handle_traits_base_c<Handle, Traits>
    and std::is_nothrow_copy_constructible_v<Traits> and std::is_nothrow_copy_assignable_v<Traits>
    and requires(const Traits & traits, Handle handle) {
        { traits.retain(handle) } noexcept -> std::same_as<void>;
        { traits.release(handle) } noexcept -> std::same_as<void>;
    };

} // namespace lcf::pty::utils
