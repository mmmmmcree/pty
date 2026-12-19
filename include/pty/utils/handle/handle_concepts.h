#pragma once

#include <pty/config/macros.h>
#include <pty/utils/handle/handle_traits.h>

#include <concepts>
#include <type_traits>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

struct adopt_handle_t { explicit adopt_handle_t() = default; };
struct retain_handle_t { explicit retain_handle_t() = default; };

inline constexpr adopt_handle_t adopt_handle {};
inline constexpr retain_handle_t retain_handle {};

template <handle_c Handle, typename Traits = handle_traits<Handle>> requires handle_traits_c<Handle, Traits> class BorrowedHandle;
template <handle_c Handle, typename Traits = unique_handle_traits<Handle>> requires unique_handle_traits_c<Handle, Traits> class UniqueHandle;
template <handle_c Handle, typename Traits = shared_handle_traits<Handle>> requires shared_handle_traits_c<Handle, Traits> class SharedHandle;

template <typename T> inline constexpr bool is_borrowed_handle_v = false;
template <handle_c Handle, typename Traits> inline constexpr bool is_borrowed_handle_v<BorrowedHandle<Handle, Traits>> = true;

template <typename T> inline constexpr bool is_unique_handle_v = false;
template <handle_c Handle, typename Traits> inline constexpr bool is_unique_handle_v<UniqueHandle<Handle, Traits>> = true;

template <typename T> inline constexpr bool is_shared_handle_v = false;
template <handle_c Handle, typename Traits> inline constexpr bool is_shared_handle_v<SharedHandle<Handle, Traits>> = true;

template <typename T> concept handle_wrapper_c = is_borrowed_handle_v<T> or is_unique_handle_v<T> or is_shared_handle_v<T>;
template <typename T> concept owning_handle_wrapper_c = is_unique_handle_v<T> or is_shared_handle_v<T>;

namespace details {

template <typename Lhs, typename Rhs>
concept compatible_handle_wrapper_pair_c =
    (not std::same_as<Lhs, Rhs>) and handle_wrapper_c<Lhs> and handle_wrapper_c<Rhs>
    and compatible_handle_pair_c<typename Lhs::handle_t, typename Lhs::handle_traits_t, typename Rhs::handle_t, typename Rhs::handle_traits_t>;

template <typename Wrapper, typename Handle, typename HandleTraits>
concept borrowable_from_c =
    handle_wrapper_c<Wrapper> and (not std::same_as<Wrapper, BorrowedHandle<Handle, HandleTraits>>)
    and compatible_borrowed_handle_c<typename Wrapper::handle_t, typename Wrapper::handle_traits_t, Handle, HandleTraits>;

template <typename Owner, typename Handle, typename HandleTraits>
concept borrowable_owner_c = owning_handle_wrapper_c<Owner> and borrowable_from_c<Owner, Handle, HandleTraits>;

template <typename Borrowed, typename Handle, typename HandleTraits>
concept compatible_borrowed_wrapper_c =
    is_borrowed_handle_v<Borrowed>
    and compatible_borrowed_handle_c<typename Borrowed::handle_t, typename Borrowed::handle_traits_t, Handle, HandleTraits>;

template <typename Owner, typename Handle, typename Traits, typename HandleTraits>
concept convertible_unique_owner_c =
    is_unique_handle_v<Owner>
    and converting_owner_handle_c<typename Owner::handle_t, typename Owner::traits_t, Handle, Traits, HandleTraits>
    and std::is_nothrow_constructible_v<Traits, typename Owner::traits_t &&>;

template <typename Owner, typename Handle, typename Traits, typename HandleTraits>
concept assignable_unique_owner_c =
    is_unique_handle_v<Owner>
    and converting_owner_handle_c<typename Owner::handle_t, typename Owner::traits_t, Handle, Traits, HandleTraits>
    and std::is_nothrow_assignable_v<Traits &, typename Owner::traits_t &&>;

template <typename Owner, typename Handle, typename Traits, typename HandleTraits>
concept adoptable_unique_owner_c =
    is_unique_handle_v<Owner>
    and ((std::same_as<typename Owner::handle_t, Handle> and std::same_as<typename Owner::traits_t, Traits>)
        or (converting_owner_handle_c<typename Owner::handle_t, typename Owner::traits_t, Handle, Traits, HandleTraits>
            and std::is_nothrow_constructible_v<Traits, typename Owner::traits_t &&>));

template <typename Owner, typename Handle, typename Traits, typename HandleTraits>
concept copy_convertible_shared_owner_c =
    is_shared_handle_v<Owner>
    and converting_owner_handle_c<typename Owner::handle_t, typename Owner::traits_t, Handle, Traits, HandleTraits>
    and std::is_nothrow_constructible_v<Traits, const typename Owner::traits_t &>;

template <typename Owner, typename Handle, typename Traits, typename HandleTraits>
concept move_convertible_shared_owner_c =
    is_shared_handle_v<Owner>
    and converting_owner_handle_c<typename Owner::handle_t, typename Owner::traits_t, Handle, Traits, HandleTraits>
    and std::is_nothrow_constructible_v<Traits, typename Owner::traits_t &&>;

} // namespace details

} // namespace lcf::pty::utils
