#pragma once

#include <pty/config/macros.h>
#include <pty/declarations/concepts.h>

#include <concepts>
#include <cstddef>
#include <memory>
#include <type_traits>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

// Non-owning: the borrowed target must outlive PseudoTerminal or be cleared before destruction.
class AnyWakeableRef
{
public:
    constexpr ~AnyWakeableRef() noexcept = default;
    constexpr AnyWakeableRef() noexcept = default;
    constexpr AnyWakeableRef(std::nullptr_t) noexcept {}
    template <wakeable_c Wakeable>
    requires (not std::same_as<std::remove_cv_t<Wakeable>, AnyWakeableRef>) and (not std::is_const_v<Wakeable>)
    constexpr AnyWakeableRef(Wakeable & wakeable) noexcept :
        m_wakeable_p(std::addressof(wakeable)),
        m_wake_f([](void * wakeable_p) noexcept { static_cast<Wakeable *>(wakeable_p)->wake(); }) {}
    constexpr AnyWakeableRef(const AnyWakeableRef &) noexcept = default;
    constexpr AnyWakeableRef(AnyWakeableRef &&) noexcept = default;
    constexpr AnyWakeableRef & operator=(const AnyWakeableRef &) noexcept = default;
    constexpr AnyWakeableRef & operator=(AnyWakeableRef &&) noexcept = default;
    constexpr explicit operator bool() const noexcept { return m_wake_f != nullptr; }
    constexpr bool operator==(const AnyWakeableRef &) const noexcept = default;
public:
    constexpr void reset() noexcept { m_wakeable_p = nullptr; m_wake_f = nullptr; }
    void wake() const noexcept { if (*this) { m_wake_f(m_wakeable_p); } }
private:
    void * m_wakeable_p = nullptr;
    void (*m_wake_f)(void *) noexcept = nullptr;
};

} // namespace lcf::pty::utils
