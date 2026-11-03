#pragma once

#include <cstdint>
#include <rf/core/buffer_handle.hpp>

namespace rf::core
{
    struct FrameSlot
    {
        std::uint64_t epoch;
        BufferHandle instance_buffer;
        std::uint32_t instance_offset;
        std::uint32_t instance_capacity;
    };
} // namespace rf::core
