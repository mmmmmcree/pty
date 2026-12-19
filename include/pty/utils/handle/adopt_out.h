#pragma once

#include <pty/config/macros.h>
#include <pty/utils/handle/handle_concepts.h>

#include <memory>

LCF_PTY_EXPORT
namespace lcf::pty::utils {

// RAII out-parameter proxy matching std::out_ptr semantics for both pointer and non-pointer handles.
template <owning_handle_wrapper_c Owner>
class OutHandleProxy
{
public:
    using owner_t = Owner;
    using handle_t = typename Owner::handle_t;
    using handle_traits_t = typename Owner::handle_traits_t;
public:
    explicit constexpr OutHandleProxy(Owner & owner) noexcept : m_owner(owner) { m_owner.reset(); }
    OutHandleProxy(const OutHandleProxy &) = delete;
    OutHandleProxy & operator=(const OutHandleProxy &) = delete;
    OutHandleProxy(OutHandleProxy &&) = delete;
    OutHandleProxy & operator=(OutHandleProxy &&) = delete;
    constexpr ~OutHandleProxy() noexcept
    {
        if (details::is_valid_handle<handle_t, handle_traits_t>(m_raw)) { m_owner.reset(adopt_handle, m_raw); }
    }
public:
    constexpr operator handle_t *() noexcept { return std::addressof(m_raw); }
    constexpr handle_t * data() noexcept { return std::addressof(m_raw); }
private:
    Owner & m_owner;
    handle_t m_raw = handle_traits_t::invalid();
};

struct adopt_out_t
{
    template <owning_handle_wrapper_c Owner>
    [[nodiscard]] constexpr OutHandleProxy<Owner> operator()(Owner & owner) const noexcept { return OutHandleProxy<Owner> {owner}; }
};

inline constexpr adopt_out_t adopt_out {};

} // namespace lcf::pty::utils
