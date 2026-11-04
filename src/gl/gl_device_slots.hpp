#pragma once

#include <cstdint>
#include <rf/gl/gl_device.hpp>

namespace rf::gl
{
    struct GlDevice::TextureSlot
    {
        std::uint32_t generation;
        std::uint32_t name;
        std::uint32_t width;
        std::uint32_t height;
        std::uint8_t format;
        std::uint8_t live;
    };

    struct GlDevice::BufferSlot
    {
        std::uint32_t generation;
        std::uint32_t name;
        std::uint32_t size_bytes;
        std::uint8_t use;
        std::uint8_t live;
    };

    struct GlDevice::PipelineSlot
    {
        std::uint32_t generation;
        std::uint32_t name;
        std::uint8_t blend;
        std::uint8_t live;
    };

    struct GlDevice::PendingGpu
    {
        std::uint32_t index;
        std::uint32_t generation;
        std::uint32_t name;
        std::uint8_t kind;
    };
} // namespace rf::gl
