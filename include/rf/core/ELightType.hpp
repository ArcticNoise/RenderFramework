#pragma once

#include <cstdint>

namespace rf::core
{
    enum class ELightType : std::uint8_t
    {
        Ambient = 1,
        Directional,
        Point,
        Spot,
    };
} // namespace rf::core
