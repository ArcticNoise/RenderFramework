#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <rf/core/sprite_rotation.hpp>

namespace
{
    std::uint32_t bits(float value)
    {
        return std::bit_cast<std::uint32_t>(value);
    }

    void expect_pair(float angle, std::uint32_t sin_bits, std::uint32_t cos_bits)
    {
        rf::core::SpriteRotation rotation{};
        rf::core::store_sprite_rotation(angle, rotation);
        EXPECT_EQ(bits(rotation.angle), bits(angle));
        EXPECT_EQ(bits(rotation.sin_angle), sin_bits) << angle;
        EXPECT_EQ(bits(rotation.cos_angle), cos_bits) << angle;
    }
} // namespace

TEST(SpriteRotation, zero_and_non_finite_skip_trigonometry)
{
    rf::core::SpriteRotation rotation{};
    rf::core::store_sprite_rotation(0.0f, rotation);
    EXPECT_EQ(bits(rotation.cos_angle), bits(1.0f));
    EXPECT_EQ(bits(rotation.sin_angle), 0u);

    rf::core::store_sprite_rotation(-0.0f, rotation);
    EXPECT_EQ(bits(rotation.angle), 0x80000000u);
    EXPECT_EQ(bits(rotation.cos_angle), bits(1.0f));
    EXPECT_EQ(bits(rotation.sin_angle), 0u);

    const float infinity = std::numeric_limits<float>::infinity();
    rf::core::store_sprite_rotation(infinity, rotation);
    EXPECT_EQ(bits(rotation.cos_angle), 0x7fc00000u);
    EXPECT_EQ(bits(rotation.sin_angle), 0x7fc00000u);

    rf::core::store_sprite_rotation(std::numeric_limits<float>::quiet_NaN(), rotation);
    EXPECT_EQ(bits(rotation.cos_angle), 0x7fc00000u);
    EXPECT_EQ(bits(rotation.sin_angle), 0x7fc00000u);
}

TEST(SpriteRotation, finite_angles_match_golden_bits)
{
    expect_pair(0.3f, 0x3e974e6du, 0x3f7490efu);
    expect_pair(1.0f, 0x3f576aa4u, 0x3f0a5140u);
    expect_pair(-0.25f, 0xbe7d5777u, 0x3f780aa5u);

    const float degree = std::numbers::pi_v<float> / 180.0f;
    expect_pair(1.0f * degree, 0x3c8ef859u, 0x3f7ff605u);
    expect_pair(45.0f * degree, 0x3f3504f3u, 0x3f3504f3u);
    expect_pair(90.0f * degree, 0x3f800000u, 0xb33b7a5du);
    expect_pair(180.0f * degree, 0xb3bb7a5du, 0xbf800000u);
    expect_pair(270.0f * degree, 0xbf800000u, 0x3249bc5cu);
    expect_pair(359.0f * degree, 0xbc8ef8c7u, 0x3f7ff605u);
}

TEST(SpriteRotation, absolute_error_is_at_most_1e_6_through_8192)
{
    for (int step = -16384; step <= 16384; ++step)
    {
        const float angle = static_cast<float>(step) * 0.5f;
        rf::core::SpriteRotation rotation{};
        rf::core::store_sprite_rotation(angle, rotation);
        EXPECT_LE(std::fabs(rotation.sin_angle - std::sin(angle)), 1.0e-6f) << angle;
        EXPECT_LE(std::fabs(rotation.cos_angle - std::cos(angle)), 1.0e-6f) << angle;
    }
}
