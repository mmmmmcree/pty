#pragma once

#include <pty/declarations/structs.h>
#include <pty/utils/storage.h>

#include <cstddef>
#include <memory_resource>
#include <span>
#include <string_view>
#include <vector>

namespace lcf::pty::details {

class ByteRing
{
public:
    static StorageRequirements getStorageRequirements(std::size_t capacity_bytes) noexcept
    {
        return container_overhead(1u) + storage_requirements_of<char>(capacity_bytes);
    }
public:
    ByteRing(std::pmr::memory_resource & resource, std::size_t capacity_bytes) :
        m_storage(capacity_bytes, '\0', std::addressof(resource)) {}
public:
    std::size_t push(std::string_view bytes) noexcept;
    std::size_t pop(std::span<char> dest) noexcept;
    void clear() noexcept;
    std::size_t size() const noexcept { return m_size; }
    std::size_t capacity() const noexcept { return m_storage.size(); }
    std::size_t freeSpace() const noexcept { return m_storage.size() - m_size; }
    bool isEmpty() const noexcept { return m_size == 0u; }
    bool isFull() const noexcept { return m_size == m_storage.size(); }
private:
    std::pmr::vector<char> m_storage;
    std::size_t m_head = 0;
    std::size_t m_size = 0;
};

} // namespace lcf::pty::details
