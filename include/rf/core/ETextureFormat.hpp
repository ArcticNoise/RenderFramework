#pragma once

#include <cstdint>

namespace rf::core
{
    enum class ETextureFormat : std::uint8_t
    {
        Rgba8Unorm = 1,
        Rgba8Srgb,
        Rgba8Normal,
    };
} // namespace rf::core
