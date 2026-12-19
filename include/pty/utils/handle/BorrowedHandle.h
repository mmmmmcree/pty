#pragma once

#include <pty/config/macros.h>
#include <pty/utils/handle/handle_ops.h>

#include <compare>
#include <concepts>
#include <cstddef>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

// Non-owning, trivially copyable view over pointer and non-pointer handles sharing layer-0 handle_traits.
template <handle_c Handle, typename Traits>
requires handle_traits_c<Handle, Traits>
class BorrowedHandle
{
public:
    using handle_t = Handle;
    using traits_t = Traits;
    using handle_traits_t = Traits;
    using borrowed_t = BorrowedHandle;
public:
    constexpr ~BorrowedHandle() noexcept = default;
    constexpr BorrowedHandle() noexcept = default;
    constexpr BorrowedHandle(std::nullptr_t) noexcept requires details::nullable_handle_c<Handle, Traits> : m_handle(Traits::invalid()) {}
    constexpr explicit BorrowedHandle(Handle handle) noexcept : m_handle(handle) {}
    constexpr BorrowedHandle(const BorrowedHandle &) noexcept = default;
    constexpr BorrowedHandle(BorrowedHandle &&) noexcept = default;
    constexpr BorrowedHandle & operator=(const BorrowedHandle &) noexcept = default;
    constexpr BorrowedHandle & operator=(BorrowedHandle &&) noexcept = default;
    template <details::borrowable_from_c<Handle, Traits> Wrapper>
    constexpr BorrowedHandle(const Wrapper & other) noexcept : m_handle(other.get()) {}
    template <details::borrowable_owner_c<Handle, Traits> Owner>
    BorrowedHandle(const Owner &&) = delete;
    constexpr BorrowedHandle & operator=(std::nullptr_t) noexcept requires details::nullable_handle_c<Handle, Traits>
    { this->reset(); return *this; }
    constexpr explicit operator bool() const noexcept { return this->isValid(); }
    constexpr bool operator==(const BorrowedHandle &) const noexcept = default;
    constexpr bool operator==(std::nullptr_t) const noexcept requires details::nullable_handle_c<Handle, Traits> { return not this->isValid(); }
    constexpr auto operator<=>(const BorrowedHandle & other) const noexcept(noexcept(std::compare_three_way {}(m_handle, other.m_handle)))
    requires std::three_way_comparable<Handle>
    { return std::compare_three_way {}(m_handle, other.m_handle); }
public:
    constexpr bool isValid() const noexcept { return details::is_valid_handle<Handle, Traits>(m_handle); }
    constexpr Handle get() const noexcept { return m_handle; }
    [[nodiscard]] constexpr BorrowedHandle borrow() const noexcept { return *this; }
    constexpr decltype(auto) operator*() const noexcept requires details::dereferenceable_handle_c<Handle, Traits> { return *m_handle; }
    constexpr Handle operator->() const noexcept requires details::dereferenceable_handle_c<Handle, Traits> { return m_handle; }
    constexpr void reset(Handle handle = Traits::invalid()) noexcept { m_handle = handle; }
    constexpr void swap(BorrowedHandle & other) noexcept { std::swap(m_handle, other.m_handle); }
public:
    friend constexpr void swap(BorrowedHandle & lhs, BorrowedHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    Handle m_handle = Traits::invalid();
};

} // namespace lcf::pty::utils
