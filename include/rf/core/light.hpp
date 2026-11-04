#pragma once

#include <cstdint>
#include <rf/core/ELightType.hpp>

namespace rf::core
{
    struct Light
    {
        ELightType type;
        float position_x;
        float position_y;
        float direction_x;
        float direction_y;
        float color_r;
        float color_g;
        float color_b;
        float intensity;
        float range;
        float inner_angle;
        float outer_angle;
        std::uint32_t tie;
    };
} // namespace rf::core
