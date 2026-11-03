#pragma once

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
        float normal_scale;
        float pad0;
        float pad1;
        float pad2;
        float pad3;
        float pad4;
    };
} // namespace rf::core
