#pragma once

#include <cstdint>
#include <rf/core/build_stats.hpp>
#include <rf/core/camera_matrices.hpp>

namespace rf::core
{
    struct DrawSpritesCommand;
    struct GpuSpriteInstance;
    struct Light;
    struct LightTile;
    struct MaterialDesc;

    struct CommandStream
    {
        float clear_r;
        float clear_g;
        float clear_b;
        float clear_a;
        CameraMatrices camera;
        DrawSpritesCommand* draws;
        std::uint32_t draw_count;
        std::uint32_t draw_capacity;
        GpuSpriteInstance* instances;
        std::uint32_t instance_count;
        std::uint32_t instance_capacity;
        BuildStats stats;
        std::uint32_t viewport_x;
        std::uint32_t viewport_y;
        std::uint32_t viewport_width;
        std::uint32_t viewport_height;
        const MaterialDesc* materials;
        std::uint32_t material_count;
        const Light* lights;
        std::uint32_t light_count;
        LightTile* tiles;
        std::uint32_t tile_count;
        std::uint32_t tile_capacity;
        std::uint32_t tiles_x;
        std::uint32_t tiles_y;

        std::uint64_t command_hash() const;
    };
} // namespace rf::core
