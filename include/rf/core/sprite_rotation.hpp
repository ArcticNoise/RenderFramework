#pragma once

#include <bit>
#include <cstdint>

namespace rf::core
{
    struct SpriteRotation
    {
        float angle;
        float cos_angle;
        float sin_angle;
    };

    // Adding 2^52 shifts the mantissa onto an integer. Subtracting it back
    // rounds to nearest even, which is the same rule on MSVC and on gcc/clang.
    inline double round_half_even(double value)
    {
        constexpr double limit = 4503599627370496.0;

        if (value >= limit || value <= -limit)
        {
            return value;
        }

        if (value >= 0.0)
        {
            return (value + limit) - limit;
        }

        return (value - limit) + limit;
    }

    // fdlibm's sine and cosine polynomial on a Cody-Waite reduction. libm sine
    // is not bit-identical across libcs, and these bits are hashed.
    inline void deterministic_sincos(float angle, float& sine, float& cosine)
    {
        constexpr double inv_pio2 = std::bit_cast<double>(0x3fe45f306dc9c883ull);
        constexpr double pio2_1 = std::bit_cast<double>(0x3ff921fb54400000ull);
        constexpr double pio2_1t = std::bit_cast<double>(0x3dd0b4611a626331ull);
        constexpr double pio2_2 = std::bit_cast<double>(0x3dd0b4611a600000ull);
        constexpr double pio2_2t = std::bit_cast<double>(0x3ba3198a2e037073ull);
        constexpr double s1 = std::bit_cast<double>(0xbfc5555555555549ull);
        constexpr double s2 = std::bit_cast<double>(0x3f8111111110f8a6ull);
        constexpr double s3 = std::bit_cast<double>(0xbf2a01a019c161d5ull);
        constexpr double s4 = std::bit_cast<double>(0x3ec71de357b1fe7dull);
        constexpr double s5 = std::bit_cast<double>(0xbe5ae5e68a2b9cebull);
        constexpr double s6 = std::bit_cast<double>(0x3de5d93a5acfd57cull);
        constexpr double c1 = std::bit_cast<double>(0x3fa555555555554cull);
        constexpr double c2 = std::bit_cast<double>(0xbf56c16c16c15177ull);
        constexpr double c3 = std::bit_cast<double>(0x3efa01a019cb1590ull);
        constexpr double c4 = std::bit_cast<double>(0xbe927e4f809c52adull);
        constexpr double c5 = std::bit_cast<double>(0x3e21ee9ebdb4b1c4ull);
        constexpr double c6 = std::bit_cast<double>(0xbda8fae9be8838d4ull);

        const double x = static_cast<double>(angle);
        const double n = round_half_even(x * inv_pio2);
        double reduced = ((x - n * pio2_1) - n * pio2_1t) - n * pio2_2;
        reduced = reduced - n * pio2_2t;
        const double z = reduced * reduced;
        const double sin_r =
            reduced + reduced * z * (s1 + z * (s2 + z * (s3 + z * (s4 + z * (s5 + z * s6)))));
        const double cos_r =
            (1.0 - 0.5 * z) + z * z * (c1 + z * (c2 + z * (c3 + z * (c4 + z * (c5 + z * c6)))));

        int quadrant = 0;
        constexpr double span = 4503599627370496.0;

        // Past 2^52 every double integer is a multiple of 4.
        if (n > -span && n < span)
        {
            std::int64_t mod = static_cast<std::int64_t>(n) % 4;

            if (mod < 0)
            {
                mod += 4;
            }

            quadrant = static_cast<int>(mod);
        }

        double sin_value = sin_r;
        double cos_value = cos_r;

        if (quadrant == 1)
        {
            sin_value = cos_r;
            cos_value = -sin_r;
        }
        else if (quadrant == 2)
        {
            sin_value = -sin_r;
            cos_value = -cos_r;
        }
        else if (quadrant == 3)
        {
            sin_value = -cos_r;
            cos_value = sin_r;
        }

        sine = static_cast<float>(sin_value);
        cosine = static_cast<float>(cos_value);
    }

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

        deterministic_sincos(angle, out.sin_angle, out.cos_angle);
    }
} // namespace rf::core
