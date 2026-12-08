#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace particles::rhi {

// Stores backend objects addressed by generation-checked handles (see Handle.h).
// Freed slots are reused with a new generation, so stale handles resolve to nullptr.
template <typename HandleT, typename T>
class HandlePool
{
public:
    HandleT Add(T object)
    {
        uint32_t index = 0;
        if (!m_freeIndices.empty())
        {
            index = m_freeIndices.back();
            m_freeIndices.pop_back();
        }
        else
        {
            index = static_cast<uint32_t>(m_slots.size());
            m_slots.emplace_back();
        }

        Slot& slot = m_slots[index];
        slot.object = std::move(object);
        ++m_count;
        return HandleT{ index, slot.generation };
    }

    T* Get(HandleT handle)
    {
        if (!handle.IsValid() || handle.index >= m_slots.size())
        {
            return nullptr;
        }
        Slot& slot = m_slots[handle.index];
        return slot.generation == handle.generation && slot.object ? &*slot.object : nullptr;
    }

    const T* Get(HandleT handle) const { return const_cast<HandlePool*>(this)->Get(handle); }

    // Removes the object and returns it so the caller can release what it owns.
    std::optional<T> Remove(HandleT handle)
    {
        if (Get(handle) == nullptr)
        {
            return std::nullopt;
        }

        Slot& slot = m_slots[handle.index];
        std::optional<T> removed = std::move(slot.object);
        slot.object.reset();
        if (++slot.generation == 0)
        {
            slot.generation = 1; // 0 is reserved for null handles
        }
        m_freeIndices.push_back(handle.index);
        --m_count;
        return removed;
    }

    template <typename Fn>
    void ForEach(Fn&& fn)
    {
        for (Slot& slot : m_slots)
        {
            if (slot.object)
            {
                fn(*slot.object);
            }
        }
    }

    void Clear()
    {
        m_slots.clear();
        m_freeIndices.clear();
        m_count = 0;
    }

    size_t Count() const { return m_count; }

private:
    struct Slot
    {
        std::optional<T> object;
        uint32_t generation = 1;
    };

    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeIndices;
    size_t m_count = 0;
};

} // namespace particles::rhi
