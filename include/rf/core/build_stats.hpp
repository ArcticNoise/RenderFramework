#pragma once

#include <cstdint>

namespace rf::core
{
    struct BuildStats
    {
        std::uint32_t sprite_count;
        std::uint32_t batch_count;
        std::uint32_t clipped_lights;
        std::uint32_t ranges_used;
    };
} // namespace rf::core
