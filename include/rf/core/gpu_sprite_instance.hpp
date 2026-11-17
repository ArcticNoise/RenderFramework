#pragma once

#include <type_traits>

namespace rf::core
{
    struct GpuSpriteInstance
    {
        float world_xx;
        float world_xy;
        float world_tx;
        float world_yx;
        float world_yy;
        float world_ty;
        float u0;
        float v0;
        float u1;
        float v1;
        float color_r;
        float color_g;
        float color_b;
        float color_a;
    };
} // namespace rf::core

static_assert(sizeof(rf::core::GpuSpriteInstance) == 56);
static_assert(std::is_trivially_copyable_v<rf::core::GpuSpriteInstance>);
static_assert(std::is_trivially_destructible_v<rf::core::GpuSpriteInstance>);
