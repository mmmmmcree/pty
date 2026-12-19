#pragma once

#include <pty/config/macros.h>
#include <pty/utils/handle/BorrowedHandle.h>

#include <compare>
#include <concepts>
#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

// Exclusive RAII owner for pointer and non-pointer handles; empty traits occupy zero bytes.
template <handle_c Handle, typename Traits>
requires unique_handle_traits_c<Handle, Traits>
class UniqueHandle
{
    template <handle_c OtherHandle, typename OtherTraits> requires unique_handle_traits_c<OtherHandle, OtherTraits> friend class UniqueHandle;
    template <handle_c OtherHandle, typename OtherTraits> requires shared_handle_traits_c<OtherHandle, OtherTraits> friend class SharedHandle;
public:
    using handle_t = Handle;
    using traits_t = Traits;
    using handle_traits_t = details::resolve_handle_traits_t<Handle, Traits>;
    using borrowed_t = BorrowedHandle<Handle, handle_traits_t>;
public:
    [[nodiscard]] static constexpr UniqueHandle adopt(Handle handle) noexcept requires std::default_initializable<Traits>
    { return UniqueHandle {adopt_handle, handle}; }
    [[nodiscard]] static constexpr UniqueHandle adopt(Handle handle, Traits traits) noexcept
    { return UniqueHandle {adopt_handle, handle, std::move(traits)}; }
public:
    constexpr ~UniqueHandle() noexcept { this->reset(); }
    constexpr UniqueHandle() noexcept requires std::default_initializable<Traits> = default;
    constexpr UniqueHandle(std::nullptr_t) noexcept
    requires std::default_initializable<Traits> and details::nullable_handle_c<Handle, handle_traits_t> : m_handle(handle_traits_t::invalid()) {}
    constexpr UniqueHandle(std::nullptr_t, Traits traits) noexcept requires details::nullable_handle_c<Handle, handle_traits_t> :
        m_handle(handle_traits_t::invalid()), m_traits(std::move(traits)) {}
    constexpr explicit UniqueHandle(Handle handle) noexcept requires std::default_initializable<Traits> : m_handle(handle) {}
    constexpr explicit UniqueHandle(Handle handle, Traits traits) noexcept : m_handle(handle), m_traits(std::move(traits)) {}
    constexpr UniqueHandle(adopt_handle_t, Handle handle) noexcept requires std::default_initializable<Traits> : m_handle(handle) {}
    constexpr UniqueHandle(adopt_handle_t, Handle handle, Traits traits) noexcept : m_handle(handle), m_traits(std::move(traits)) {}
    UniqueHandle(const UniqueHandle &) = delete;
    UniqueHandle & operator=(const UniqueHandle &) = delete;
    constexpr UniqueHandle(UniqueHandle && other) noexcept :
        m_handle(std::exchange(other.m_handle, handle_traits_t::invalid())), m_traits(std::move(other.m_traits)) {}
    template <details::convertible_unique_owner_c<Handle, Traits, handle_traits_t> OtherUnique>
    constexpr UniqueHandle(OtherUnique && other) noexcept : m_handle(other.detach()), m_traits(std::move(other.m_traits)) {}
    constexpr UniqueHandle & operator=(UniqueHandle && other) noexcept
    {
        if (this != &other) { this->reset(other.detach(), std::move(other.m_traits)); }
        return *this;
    }
    template <details::assignable_unique_owner_c<Handle, Traits, handle_traits_t> OtherUnique>
    constexpr UniqueHandle & operator=(OtherUnique && other) noexcept
    {
        const Handle next_handle = other.detach();
        const Handle old_handle = std::exchange(m_handle, next_handle);
        Traits old_traits = std::exchange(m_traits, std::move(other.m_traits));
        if (old_handle != next_handle and details::is_valid_handle<Handle, handle_traits_t>(old_handle)) { old_traits.destroy(old_handle); }
        return *this;
    }
    constexpr UniqueHandle & operator=(std::nullptr_t) noexcept requires details::nullable_handle_c<Handle, handle_traits_t>
    { this->reset(); return *this; }
    constexpr explicit operator bool() const noexcept { return this->isValid(); }
    constexpr bool operator==(const UniqueHandle & other) const noexcept { return m_handle == other.m_handle; }
    constexpr bool operator==(std::nullptr_t) const noexcept requires details::nullable_handle_c<Handle, handle_traits_t> { return not this->isValid(); }
    constexpr auto operator<=>(const UniqueHandle & other) const noexcept(noexcept(std::compare_three_way {}(m_handle, other.m_handle)))
    requires std::three_way_comparable<Handle>
    { return std::compare_three_way {}(m_handle, other.m_handle); }
public:
    constexpr bool isValid() const noexcept { return details::is_valid_handle<Handle, handle_traits_t>(m_handle); }
    constexpr Handle get() const noexcept { return m_handle; }
    [[nodiscard]] constexpr borrowed_t borrow() const & noexcept { return borrowed_t {m_handle}; }
    borrowed_t borrow() const && = delete;
    constexpr decltype(auto) operator*() const noexcept requires details::dereferenceable_handle_c<Handle, handle_traits_t> { return *m_handle; }
    constexpr Handle operator->() const noexcept requires details::dereferenceable_handle_c<Handle, handle_traits_t> { return m_handle; }
    [[nodiscard]] constexpr Handle detach() noexcept { return std::exchange(m_handle, handle_traits_t::invalid()); }
    [[nodiscard]] constexpr Handle * put() noexcept { this->reset(); return std::addressof(m_handle); }
    constexpr void reset(Handle handle = handle_traits_t::invalid()) noexcept
    {
        const Handle old_handle = std::exchange(m_handle, handle);
        if (old_handle != handle and details::is_valid_handle<Handle, handle_traits_t>(old_handle)) { m_traits.destroy(old_handle); }
    }
    constexpr void reset(Handle handle, Traits traits) noexcept
    {
        const Handle old_handle = std::exchange(m_handle, handle);
        Traits old_traits = std::exchange(m_traits, std::move(traits));
        if (old_handle != handle and details::is_valid_handle<Handle, handle_traits_t>(old_handle)) { old_traits.destroy(old_handle); }
    }
    constexpr void reset(adopt_handle_t, Handle handle) noexcept { this->reset(handle); }
    constexpr void reset(adopt_handle_t, Handle handle, Traits traits) noexcept { this->reset(handle, std::move(traits)); }
    constexpr void swap(UniqueHandle & other) noexcept
    {
        std::swap(m_handle, other.m_handle);
        if constexpr (not std::is_empty_v<Traits>) { std::ranges::swap(m_traits, other.m_traits); }
    }
public:
    friend constexpr void swap(UniqueHandle & lhs, UniqueHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    Handle m_handle = handle_traits_t::invalid();
    LCF_PTY_NO_UNIQUE_ADDRESS Traits m_traits {};
};

} // namespace lcf::pty::utils
