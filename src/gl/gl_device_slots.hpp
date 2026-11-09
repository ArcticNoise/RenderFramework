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
        std::uint8_t locations_ready;
        std::int32_t loc_clip;
        std::int32_t loc_albedo;
        std::int32_t loc_normal;
        std::int32_t loc_ambient;
        std::int32_t loc_directional_count;
        std::int32_t loc_directional_dir;
        std::int32_t loc_directional_color;
        std::int32_t loc_point_count;
        std::int32_t loc_point_pos;
        std::int32_t loc_point_color;
        std::int32_t loc_point_spot;
        std::int32_t loc_tile_lights;
        std::int32_t loc_use_tiles;
        std::int32_t loc_tiles_x;
        std::int32_t loc_tiles_y;
        std::int32_t loc_viewport_x;
        std::int32_t loc_viewport_y;
        std::int32_t loc_alpha_cutoff;
        std::int32_t loc_premultiply;
        std::int32_t loc_encode_srgb;
    };

    struct GlDevice::PendingGpu
    {
        std::uint32_t index;
        std::uint32_t generation;
        std::uint32_t name;
        std::uint8_t kind;
    };
} // namespace rf::gl
