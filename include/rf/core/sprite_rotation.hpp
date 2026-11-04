#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

#if !defined(_WIN32)
extern "C" void sincosf(float angle, float* sine, float* cosine) noexcept;
#endif

namespace rf::core
{
    struct SpriteRotation
    {
        float angle;
        float cos_angle;
        float sin_angle;
    };

    inline void store_sprite_rotation(float angle, SpriteRotation& out)
    {
        out.angle = angle;

        if (angle == 0.0f)
        {
            out.cos_angle = 1.0f;
            out.sin_angle = 0.0f;
            return;
        }

        const std::uint32_t bits = std::bit_cast<std::uint32_t>(angle);

        if ((bits & 0x7f800000u) == 0x7f800000u)
        {
            const float quiet_nan = std::bit_cast<float>(0x7fc00000u);
            out.cos_angle = quiet_nan;
            out.sin_angle = quiet_nan;
            return;
        }

#if defined(_WIN32)
        out.sin_angle = std::sin(angle);
        out.cos_angle = std::cos(angle);
#else
        float sine = 0.0f;
        float cosine = 0.0f;
        sincosf(angle, &sine, &cosine);
        out.sin_angle = sine;
        out.cos_angle = cosine;
#endif
    }
} // namespace rf::core
