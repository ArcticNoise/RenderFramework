#pragma once

#include <cstdint>

namespace rf::platform
{
    enum class EMouseButton : std::uint8_t
    {
        Left = 1,
        Right,
        Middle,
    };
} // namespace rf::platform
