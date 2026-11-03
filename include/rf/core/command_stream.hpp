#pragma once

#include <cstdint>
#include <rf/core/build_stats.hpp>
#include <rf/core/camera_matrices.hpp>

namespace rf::core
{
    struct DrawSpritesCommand;
    struct GpuSpriteInstance;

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

        std::uint64_t command_hash() const;
    };
} // namespace rf::core
