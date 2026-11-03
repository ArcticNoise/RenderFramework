#pragma once

#include <cstdint>

namespace rf::core
{
    struct FrameRingDesc
    {
        std::uint32_t frames_in_flight;
        std::uint32_t instance_capacity;
    };

    constexpr std::uint32_t k_frames_in_flight_default = 2;
} // namespace rf::core
