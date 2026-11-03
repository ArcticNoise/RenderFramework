#pragma once

#include <cstdint>

namespace rf::core
{
    struct Camera
    {
        float center_x;
        float center_y;
        float half_extent_y;
        float aspect;
        std::uint32_t viewport_x;
        std::uint32_t viewport_y;
        std::uint32_t viewport_width;
        std::uint32_t viewport_height;
        float clear_r;
        float clear_g;
        float clear_b;
        float clear_a;
    };
} // namespace rf::core
