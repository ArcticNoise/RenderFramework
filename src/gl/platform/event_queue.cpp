#include "event_queue.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <rf/platform/event.hpp>

namespace rf::platform
{
    void event_queue_init(EventQueue& queue)
    {
        queue.data = nullptr;
        queue.count = 0;
        queue.capacity = 0;
    }

    void event_queue_free(EventQueue& queue)
    {
        std::free(queue.data);
        event_queue_init(queue);
    }

    rf::core::EStatus event_queue_reserve(EventQueue& queue, std::uint32_t extra)
    {
        if (extra > (std::numeric_limits<std::uint32_t>::max)() - queue.count)
        {
            return rf::core::EStatus::OutOfMemory;
        }

        const std::uint32_t need = queue.count + extra;

        if (need <= queue.capacity)
        {
            return rf::core::EStatus::Ok;
        }

        std::uint32_t capacity = queue.capacity == 0 ? 8u : queue.capacity;

        while (capacity < need)
        {
            if (capacity > (std::numeric_limits<std::uint32_t>::max)() / 2u)
            {
                capacity = need;
                break;
            }

            capacity *= 2u;
        }

        const std::size_t count = capacity;

        if (sizeof(Event) > (std::numeric_limits<std::size_t>::max)() / count)
        {
            return rf::core::EStatus::OutOfMemory;
        }

        void* const grown = std::realloc(queue.data, sizeof(Event) * count);

        if (grown == nullptr)
        {
            return rf::core::EStatus::OutOfMemory;
        }

        queue.data = static_cast<Event*>(grown);
        queue.capacity = capacity;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus event_queue_push(EventQueue& queue, const Event& event)
    {
        const rf::core::EStatus reserved = event_queue_reserve(queue, 1);

        if (reserved != rf::core::EStatus::Ok)
        {
            return reserved;
        }

        queue.data[queue.count] = event;
        ++queue.count;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus event_queue_drain(EventQueue& queue,
                                        Event* out,
                                        std::uint32_t capacity,
                                        std::uint32_t& count)
    {
        const std::uint32_t amount = capacity < queue.count ? capacity : queue.count;

        if (amount > 0)
        {
            std::memcpy(out, queue.data, sizeof(Event) * amount);
            const std::uint32_t remain = queue.count - amount;
            std::memmove(queue.data, queue.data + amount, sizeof(Event) * remain);
            queue.count = remain;
        }

        count = amount;
        return rf::core::EStatus::Ok;
    }
} // namespace rf::platform
