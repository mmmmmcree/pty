#include "internal/ByteRing.h"

#include <algorithm>
#include <ranges>

namespace lcf::pty::details {

namespace stdr = std::ranges;

std::size_t ByteRing::push(std::string_view bytes) noexcept
{
    const std::size_t cap = m_storage.size();
    const std::size_t to_write = std::min(bytes.size(), cap - m_size);
    if (to_write == 0u) { return 0u; }

    const std::size_t tail = (m_head + m_size) % cap;
    const std::size_t first_chunk = std::min(to_write, cap - tail);
    stdr::copy(bytes.substr(0u, first_chunk), m_storage.begin() + static_cast<std::ptrdiff_t>(tail));
    if (const std::size_t second_chunk = to_write - first_chunk; second_chunk > 0u) {
        stdr::copy(bytes.substr(first_chunk, second_chunk), m_storage.begin());
    }
    m_size += to_write;
    return to_write;
}

std::size_t ByteRing::pop(std::span<char> dest) noexcept
{
    const std::size_t cap = m_storage.size();
    const std::size_t to_read = std::min(dest.size(), m_size);
    if (to_read == 0u) { return 0u; }

    const std::size_t first_chunk = std::min(to_read, cap - m_head);
    const std::span<const char> storage_view {m_storage};
    stdr::copy(storage_view.subspan(m_head, first_chunk), dest.begin());
    if (const std::size_t second_chunk = to_read - first_chunk; second_chunk > 0u) {
        stdr::copy(storage_view.first(second_chunk), dest.subspan(first_chunk).begin());
    }
    m_head = (m_head + to_read) % cap;
    m_size -= to_read;
    if (m_size == 0u) { m_head = 0u; }
    return to_read;
}

void ByteRing::clear() noexcept
{
    m_head = 0u;
    m_size = 0u;
}

} // namespace lcf::pty::details
