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

// Intrusive reference-counted handle for pointer and non-pointer handles; zero control-block allocation.
template <handle_c Handle, typename Traits>
requires shared_handle_traits_c<Handle, Traits>
class SharedHandle
{
    template <handle_c OtherHandle, typename OtherTraits> requires shared_handle_traits_c<OtherHandle, OtherTraits> friend class SharedHandle;
public:
    using handle_t = Handle;
    using traits_t = Traits;
    using handle_traits_t = details::resolve_handle_traits_t<Handle, Traits>;
    using borrowed_t = BorrowedHandle<Handle, handle_traits_t>;
public:
    [[nodiscard]] static constexpr SharedHandle adopt(Handle handle) noexcept requires std::default_initializable<Traits>
    { return SharedHandle {adopt_handle, handle}; }
    [[nodiscard]] static constexpr SharedHandle adopt(Handle handle, Traits traits) noexcept
    { return SharedHandle {adopt_handle, handle, std::move(traits)}; }
    template <details::adoptable_unique_owner_c<Handle, Traits, handle_traits_t> OtherUnique>
    [[nodiscard]] static constexpr SharedHandle adopt(OtherUnique && unique) noexcept
    {
        const Handle raw = static_cast<Handle>(unique.detach());
        return SharedHandle {adopt_handle, raw, Traits {std::move(unique.m_traits)}};
    }
    [[nodiscard]] static constexpr SharedHandle retain(Handle handle) noexcept requires std::default_initializable<Traits>
    { return SharedHandle {retain_handle, handle}; }
    [[nodiscard]] static constexpr SharedHandle retain(Handle handle, Traits traits) noexcept
    { return SharedHandle {retain_handle, handle, std::move(traits)}; }
    template <details::compatible_borrowed_wrapper_c<Handle, handle_traits_t> Borrowed>
    requires std::default_initializable<Traits>
    [[nodiscard]] static constexpr SharedHandle retain(Borrowed borrowed) noexcept { return SharedHandle {retain_handle, static_cast<Handle>(borrowed.get())}; }
    template <details::compatible_borrowed_wrapper_c<Handle, handle_traits_t> Borrowed>
    [[nodiscard]] static constexpr SharedHandle retain(Borrowed borrowed, Traits traits) noexcept
    { return SharedHandle {retain_handle, static_cast<Handle>(borrowed.get()), std::move(traits)}; }
public:
    constexpr ~SharedHandle() noexcept { this->reset(); }
    constexpr SharedHandle() noexcept requires std::default_initializable<Traits> = default;
    constexpr SharedHandle(std::nullptr_t) noexcept
    requires std::default_initializable<Traits> and details::nullable_handle_c<Handle, handle_traits_t> : m_handle(handle_traits_t::invalid()) {}
    constexpr SharedHandle(std::nullptr_t, Traits traits) noexcept requires details::nullable_handle_c<Handle, handle_traits_t> :
        m_handle(handle_traits_t::invalid()), m_traits(std::move(traits)) {}
    constexpr SharedHandle(adopt_handle_t, Handle handle) noexcept requires std::default_initializable<Traits> : m_handle(handle) {}
    constexpr SharedHandle(adopt_handle_t, Handle handle, Traits traits) noexcept : m_handle(handle), m_traits(std::move(traits)) {}
    constexpr SharedHandle(retain_handle_t, Handle handle) noexcept requires std::default_initializable<Traits> : m_handle(handle)
    { retain_if_valid(m_traits, m_handle); }
    constexpr SharedHandle(retain_handle_t, Handle handle, Traits traits) noexcept : m_handle(handle), m_traits(std::move(traits))
    { retain_if_valid(m_traits, m_handle); }
    constexpr SharedHandle(const SharedHandle & other) noexcept : m_handle(other.m_handle), m_traits(other.m_traits)
    { retain_if_valid(m_traits, m_handle); }
    constexpr SharedHandle(SharedHandle && other) noexcept :
        m_handle(std::exchange(other.m_handle, handle_traits_t::invalid())), m_traits(std::move(other.m_traits)) {}
    template <details::copy_convertible_shared_owner_c<Handle, Traits, handle_traits_t> OtherShared>
    constexpr SharedHandle(const OtherShared & other) noexcept : m_handle(other.m_handle), m_traits(other.m_traits)
    { retain_if_valid(m_traits, m_handle); }
    template <details::move_convertible_shared_owner_c<Handle, Traits, handle_traits_t> OtherShared>
    constexpr SharedHandle(OtherShared && other) noexcept : m_handle(other.detach()), m_traits(std::move(other.m_traits)) {}
    constexpr SharedHandle & operator=(const SharedHandle & other) noexcept
    {
        if (this != &other) { this->resetRetain(other.m_handle, other.m_traits); }
        return *this;
    }
    constexpr SharedHandle & operator=(SharedHandle && other) noexcept
    {
        if (this != &other) { this->reset(adopt_handle, other.detach(), std::move(other.m_traits)); }
        return *this;
    }
    template <details::copy_convertible_shared_owner_c<Handle, Traits, handle_traits_t> OtherShared>
    constexpr SharedHandle & operator=(const OtherShared & other) noexcept { SharedHandle copy {other}; this->swap(copy); return *this; }
    template <details::move_convertible_shared_owner_c<Handle, Traits, handle_traits_t> OtherShared>
    constexpr SharedHandle & operator=(OtherShared && other) noexcept { SharedHandle moved {std::move(other)}; this->swap(moved); return *this; }
    constexpr SharedHandle & operator=(std::nullptr_t) noexcept requires details::nullable_handle_c<Handle, handle_traits_t>
    { this->reset(); return *this; }
    constexpr explicit operator bool() const noexcept { return this->isValid(); }
    constexpr bool operator==(const SharedHandle & other) const noexcept { return m_handle == other.m_handle; }
    constexpr bool operator==(std::nullptr_t) const noexcept requires details::nullable_handle_c<Handle, handle_traits_t> { return not this->isValid(); }
    constexpr auto operator<=>(const SharedHandle & other) const noexcept(noexcept(std::compare_three_way {}(m_handle, other.m_handle)))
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
    constexpr void reset() noexcept { this->reset(adopt_handle, handle_traits_t::invalid()); }
    constexpr void reset(adopt_handle_t, Handle handle) noexcept
    {
        const Handle old_handle = std::exchange(m_handle, handle);
        release_if_valid(m_traits, old_handle);
    }
    constexpr void reset(adopt_handle_t, Handle handle, Traits traits) noexcept
    {
        const Handle old_handle = std::exchange(m_handle, handle);
        Traits old_traits = std::exchange(m_traits, std::move(traits));
        release_if_valid(old_traits, old_handle);
    }
    constexpr void reset(retain_handle_t, Handle handle) noexcept
    {
        if (m_handle == handle) { return; }
        retain_if_valid(m_traits, handle);
        const Handle old_handle = std::exchange(m_handle, handle);
        release_if_valid(m_traits, old_handle);
    }
    constexpr void reset(retain_handle_t, Handle handle, Traits traits) noexcept { this->resetRetain(handle, std::move(traits)); }
    template <details::compatible_borrowed_wrapper_c<Handle, handle_traits_t> Borrowed>
    constexpr void reset(retain_handle_t, Borrowed borrowed) noexcept { this->reset(retain_handle, static_cast<Handle>(borrowed.get())); }
    template <details::compatible_borrowed_wrapper_c<Handle, handle_traits_t> Borrowed>
    constexpr void reset(retain_handle_t, Borrowed borrowed, Traits traits) noexcept
    { this->reset(retain_handle, static_cast<Handle>(borrowed.get()), std::move(traits)); }
    constexpr void swap(SharedHandle & other) noexcept
    {
        std::swap(m_handle, other.m_handle);
        if constexpr (not std::is_empty_v<Traits>) { std::ranges::swap(m_traits, other.m_traits); }
    }
public:
    friend constexpr void swap(SharedHandle & lhs, SharedHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    static constexpr void retain_if_valid(const Traits & traits, Handle handle) noexcept
    {
        if (details::is_valid_handle<Handle, handle_traits_t>(handle)) { traits.retain(handle); }
    }
    static constexpr void release_if_valid(const Traits & traits, Handle handle) noexcept
    {
        if (details::is_valid_handle<Handle, handle_traits_t>(handle)) { traits.release(handle); }
    }
private:
    template <typename TraitsArg>
    constexpr void resetRetain(Handle handle, TraitsArg && traits) noexcept
    {
        if (m_handle == handle and details::are_traits_equal(m_traits, traits)) { return; }
        // Retain before replacing/releasing so parent->child reassignment never destroys the source early.
        retain_if_valid(traits, handle);
        const Handle old_handle = std::exchange(m_handle, handle);
        Traits old_traits = std::exchange(m_traits, std::forward<TraitsArg>(traits));
        release_if_valid(old_traits, old_handle);
    }
private:
    Handle m_handle = handle_traits_t::invalid();
    LCF_PTY_NO_UNIQUE_ADDRESS Traits m_traits {};
};

} // namespace lcf::pty::utils
