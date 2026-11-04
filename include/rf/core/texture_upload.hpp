#pragma once

#include <cstdint>

namespace rf::core
{
    struct TextureUpload
    {
        const std::uint8_t* pixels;
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t stride_bytes;
    };
} // namespace rf::core
