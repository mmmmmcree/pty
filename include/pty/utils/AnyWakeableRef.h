#pragma once

#include <pty/config/macros.h>
#include <pty/declarations/concepts.h>

#include <concepts>
#include <cstddef>
#include <memory>
#include <type_traits>

LCF_PTY_EXPORT
namespace lcf::pty {

// Non-owning type-erased wake target; must outlive PseudoTerminal or be cleared before destruction.
class AnyWakeableRef
{
public:
    ~AnyWakeableRef() noexcept = default;
    constexpr AnyWakeableRef() noexcept = default;
    constexpr AnyWakeableRef(std::nullptr_t) noexcept {}
    constexpr AnyWakeableRef(const AnyWakeableRef &) noexcept = default;
    constexpr AnyWakeableRef(AnyWakeableRef &&) noexcept = default;
    constexpr AnyWakeableRef & operator=(const AnyWakeableRef &) noexcept = default;
    constexpr AnyWakeableRef & operator=(AnyWakeableRef &&) noexcept = default;
    template <wakeable_c Target>
    requires (not std::same_as<std::remove_cv_t<Target>, AnyWakeableRef>) and (not std::is_const_v<Target>)
    AnyWakeableRef(Target & target) noexcept :
        m_object_p(std::addressof(target)),
        m_wake_fn([](void * object_p) noexcept { static_cast<Target *>(object_p)->wake(); }) {}
public:
    constexpr explicit operator bool() const noexcept { return m_object_p != nullptr and m_wake_fn != nullptr; }
    constexpr bool operator==(const AnyWakeableRef &) const noexcept = default;
    void wake() const noexcept { if (*this) { m_wake_fn(m_object_p); } }
    constexpr void reset() noexcept { m_object_p = nullptr; m_wake_fn = nullptr; }
private:
    using wake_fn_t = void(*)(void *) noexcept;
    void * m_object_p = nullptr;
    wake_fn_t m_wake_fn = nullptr;
};

} // namespace lcf::pty
