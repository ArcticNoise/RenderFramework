#pragma once

#include <cstdint>
#include <rf/core/ETextureFormat.hpp>

namespace rf::core
{
    struct TextureDesc
    {
        std::uint32_t width;
        std::uint32_t height;
        ETextureFormat format;
    };
} // namespace rf::core
