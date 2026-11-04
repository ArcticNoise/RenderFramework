#pragma once

#include <cstdint>

namespace rf::core
{
    constexpr std::uint32_t k_tile_size = 128;
    constexpr std::uint32_t k_max_lights_per_tile = 16;
    constexpr std::uint32_t k_max_directional_lights = 4;
    constexpr std::uint32_t k_max_lights = 256;

    struct LightTile
    {
        std::uint32_t count;
        std::uint32_t indices[k_max_lights_per_tile];
    };
} // namespace rf::core
