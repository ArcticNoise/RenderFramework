#pragma once

#include <cstdint>
#include <rf/core/EStatus.hpp>

namespace rf::platform
{
    struct Event;

    struct EventQueue
    {
        Event* data;
        std::uint32_t count;
        std::uint32_t capacity;
    };

    void event_queue_init(EventQueue& queue);
    void event_queue_free(EventQueue& queue);
    rf::core::EStatus event_queue_reserve(EventQueue& queue, std::uint32_t extra);
    rf::core::EStatus event_queue_push(EventQueue& queue, const Event& event);
    rf::core::EStatus event_queue_drain(EventQueue& queue,
                                        Event* out,
                                        std::uint32_t capacity,
                                        std::uint32_t& count);
} // namespace rf::platform
