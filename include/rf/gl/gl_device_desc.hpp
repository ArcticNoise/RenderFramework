#pragma once

#include <cstdint>

namespace rf::gl
{
    struct GlDeviceDesc
    {
        std::uint32_t frames_in_flight;
        std::uint32_t instance_capacity;
        std::uint32_t texture_capacity;
        std::uint32_t buffer_capacity;
        std::uint32_t pipeline_capacity;
    };
} // namespace rf::gl
