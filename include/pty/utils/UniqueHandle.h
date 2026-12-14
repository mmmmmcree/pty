#pragma once

#include <pty/config/macros.h>

#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

LCF_PTY_EXPORT
namespace lcf::pty {

template <typename HandleT, typename Traits>
concept unique_handle_traits_c =
    std::regular<HandleT>
    and requires(HandleT handle) {
        { Traits::invalid() } noexcept -> std::same_as<HandleT>;
        { Traits::close(handle) } noexcept -> std::same_as<void>;
    };

// Zero-overhead RAII owner for pointers and OS handles (supports custom sentinels such as HANDLE or int fd).
template <typename HandleT, typename Traits>
requires unique_handle_traits_c<HandleT, Traits>
class UniqueHandle
{
public:
    using handle_t = HandleT;
    using traits_t = Traits;
public:
    constexpr ~UniqueHandle() noexcept { this->reset(); }
    constexpr UniqueHandle() noexcept = default;
    constexpr explicit UniqueHandle(HandleT handle) noexcept : m_handle(handle) {}
    UniqueHandle(const UniqueHandle &) = delete;
    UniqueHandle & operator=(const UniqueHandle &) = delete;
    constexpr UniqueHandle(UniqueHandle && other) noexcept :
        m_handle(std::exchange(other.m_handle, Traits::invalid())) {}
    constexpr UniqueHandle & operator=(UniqueHandle && other) noexcept
    {
        if (this != &other) { this->reset(other.release()); }
        return *this;
    }
    constexpr explicit operator bool() const noexcept { return this->isValid(); }
    constexpr bool operator==(const UniqueHandle &) const noexcept = default;
    template <typename P = HandleT>
    requires std::is_pointer_v<P>
    constexpr bool operator==(std::nullptr_t) const noexcept { return m_handle == nullptr; }
public:
    constexpr bool isValid() const noexcept { return is_valid_handle(m_handle); }
    constexpr HandleT get() const noexcept { return m_handle; }
    template <typename P = HandleT>
    requires std::is_pointer_v<P> and (not std::is_void_v<std::remove_pointer_t<P>>)
    constexpr std::remove_pointer_t<P> & operator*() const noexcept { return *m_handle; }
    template <typename P = HandleT>
    requires std::is_pointer_v<P> and (not std::is_void_v<std::remove_pointer_t<P>>)
    constexpr P operator->() const noexcept { return m_handle; }
    [[nodiscard]] constexpr HandleT release() noexcept { return std::exchange(m_handle, Traits::invalid()); }
    constexpr void reset(HandleT handle = Traits::invalid()) noexcept
    {
        const HandleT old = std::exchange(m_handle, handle);
        if (old != handle and is_valid_handle(old)) { Traits::close(old); }
    }
    constexpr void swap(UniqueHandle & other) noexcept { std::swap(m_handle, other.m_handle); }
public:
    friend constexpr void swap(UniqueHandle & lhs, UniqueHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    static constexpr bool is_valid_handle(HandleT handle) noexcept
    {
        if constexpr (requires(HandleT h) { { Traits::isValid(h) } noexcept -> std::convertible_to<bool>; }) {
            return static_cast<bool>(Traits::isValid(handle));
        } else {
            return handle != Traits::invalid();
        }
    }
private:
    HandleT m_handle = Traits::invalid();
};

} // namespace lcf::pty
