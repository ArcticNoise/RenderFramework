#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <rf/rf.hpp>
#include <type_traits>

static_assert(std::is_trivially_copyable_v<rf::core::Camera>);
static_assert(std::is_trivially_destructible_v<rf::core::Camera>);
static_assert(std::is_trivially_copyable_v<rf::core::CameraMatrices>);
static_assert(std::is_trivially_destructible_v<rf::core::CameraMatrices>);
static_assert(std::is_trivially_copyable_v<rf::core::RenderScene>);
static_assert(std::is_trivially_destructible_v<rf::core::RenderScene>);

namespace
{
    // Column-major glOrtho for center (0, 0), half_extent_y 1, aspect 1, near -1, far 1.
    // Translation is -0, not +0: negating a +0 center keeps the sign through the divide.
    constexpr float k_unit_clip[16] = {
        1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -1.0f,
        0.0f,
        -0.0f,
        -0.0f,
        0.0f,
        1.0f,
    };

    // center (2, -4), half_extent_y 2, aspect 2. Translation lives at indices 12 and 13.
    constexpr float k_offset_clip[16] = {
        0.25f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        0.5f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -1.0f,
        0.0f,
        -0.5f,
        2.0f,
        0.0f,
        1.0f,
    };

    // half_extent_y -1 mirrors both axes. -0 divided by a negative half is +0.
    constexpr float k_mirrored_clip[16] = {
        -1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        1.0f,
    };

    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[0]) == 0x3f800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[5]) == 0x3f800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[10]) == 0xbf800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[12]) == 0x80000000u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[13]) == 0x80000000u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[14]) == 0u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[15]) == 0x3f800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_unit_clip[1]) == 0u);
    static_assert(std::bit_cast<std::uint32_t>(k_offset_clip[0]) == 0x3e800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_offset_clip[5]) == 0x3f000000u);
    static_assert(std::bit_cast<std::uint32_t>(k_offset_clip[12]) == 0xbf000000u);
    static_assert(std::bit_cast<std::uint32_t>(k_offset_clip[13]) == 0x40000000u);
    static_assert(std::bit_cast<std::uint32_t>(k_mirrored_clip[0]) == 0xbf800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_mirrored_clip[5]) == 0xbf800000u);
    static_assert(std::bit_cast<std::uint32_t>(k_mirrored_clip[12]) == 0u);
    static_assert(std::bit_cast<std::uint32_t>(k_mirrored_clip[13]) == 0u);

    rf::core::Camera unit_camera()
    {
        rf::core::Camera camera{};
        camera.center_x = 0.0f;
        camera.center_y = 0.0f;
        camera.half_extent_y = 1.0f;
        camera.aspect = 1.0f;
        camera.viewport_x = 0;
        camera.viewport_y = 0;
        camera.viewport_width = 1;
        camera.viewport_height = 1;
        camera.clear_r = 0.1f;
        camera.clear_g = 0.2f;
        camera.clear_b = 0.3f;
        camera.clear_a = 0.4f;
        return camera;
    }

    void expect_bits(const rf::core::CameraMatrices& matrices, const float (&expected)[16])
    {
        for (std::uint32_t i = 0; i < 16; ++i)
        {
            EXPECT_EQ(std::bit_cast<std::uint32_t>(matrices.clip[i]),
                      std::bit_cast<std::uint32_t>(expected[i]))
                << "index " << i;
        }
    }

    rf::core::CameraMatrices sentinel_matrices()
    {
        rf::core::CameraMatrices matrices{};

        for (float& value : matrices.clip)
        {
            value = 42.0f;
        }

        return matrices;
    }

    void expect_unchanged(const rf::core::CameraMatrices& matrices)
    {
        for (const float value : matrices.clip)
        {
            EXPECT_EQ(std::bit_cast<std::uint32_t>(value), std::bit_cast<std::uint32_t>(42.0f));
        }
    }
} // namespace

TEST(CameraMatrices, unit_ortho_matches_hand_computed_bits)
{
    const rf::core::Camera camera = unit_camera();
    rf::core::CameraMatrices matrices = sentinel_matrices();

    EXPECT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    expect_bits(matrices, k_unit_clip);
}

TEST(CameraMatrices, second_call_matches_bits)
{
    const rf::core::Camera camera = unit_camera();
    rf::core::CameraMatrices first{};
    rf::core::CameraMatrices second{};

    ASSERT_EQ(rf::core::camera_matrices(camera, first), rf::core::EStatus::Ok);
    ASSERT_EQ(rf::core::camera_matrices(camera, second), rf::core::EStatus::Ok);
    expect_bits(first, k_unit_clip);
    expect_bits(second, k_unit_clip);

    ASSERT_EQ(rf::core::camera_matrices(camera, first), rf::core::EStatus::Ok);
    expect_bits(first, k_unit_clip);
}

TEST(CameraMatrices, offset_translation_is_column_major)
{
    rf::core::Camera camera = unit_camera();
    camera.center_x = 2.0f;
    camera.center_y = -4.0f;
    camera.half_extent_y = 2.0f;
    camera.aspect = 2.0f;
    camera.viewport_x = 8;
    camera.viewport_y = 16;
    camera.viewport_width = 640;
    camera.viewport_height = 320;
    camera.clear_r = 1.0f;

    rf::core::CameraMatrices first = sentinel_matrices();
    rf::core::CameraMatrices second = sentinel_matrices();

    ASSERT_EQ(rf::core::camera_matrices(camera, first), rf::core::EStatus::Ok);
    ASSERT_EQ(rf::core::camera_matrices(camera, second), rf::core::EStatus::Ok);
    expect_bits(first, k_offset_clip);
    expect_bits(second, k_offset_clip);
}

TEST(CameraMatrices, negative_half_extent_mirrors)
{
    rf::core::Camera camera = unit_camera();
    camera.half_extent_y = -1.0f;
    camera.aspect = -1.0f;

    rf::core::CameraMatrices matrices = sentinel_matrices();

    // half_x = (-1) * (-1) = +1, so x stays +1 and y is -1.
    // clip[12] = -0 / +1 = -0. clip[13] = -0 / -1 = +0.
    constexpr float expected[16] = {
        1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -1.0f,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        -1.0f,
        0.0f,
        -0.0f,
        0.0f,
        0.0f,
        1.0f,
    };
    static_assert(std::bit_cast<std::uint32_t>(expected[12]) == 0x80000000u);
    static_assert(std::bit_cast<std::uint32_t>(expected[13]) == 0u);

    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    expect_bits(matrices, expected);

    camera.aspect = 1.0f;
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    expect_bits(matrices, k_mirrored_clip);
}

TEST(CameraMatrices, max_viewport_is_not_a_matrix_term)
{
    rf::core::Camera camera = unit_camera();
    camera.viewport_x = std::numeric_limits<std::uint32_t>::max();
    camera.viewport_y = std::numeric_limits<std::uint32_t>::max();
    camera.viewport_width = std::numeric_limits<std::uint32_t>::max();
    camera.viewport_height = std::numeric_limits<std::uint32_t>::max();

    rf::core::CameraMatrices matrices = sentinel_matrices();

    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    expect_bits(matrices, k_unit_clip);
}

TEST(CameraMatrices, aspect_zero_is_invalid_argument)
{
    rf::core::Camera camera = unit_camera();
    camera.aspect = 0.0f;
    rf::core::CameraMatrices matrices = sentinel_matrices();

    EXPECT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);

    camera.aspect = -0.0f;
    EXPECT_TRUE(std::signbit(camera.aspect));
    EXPECT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);
}

TEST(CameraMatrices, half_extent_zero_is_invalid_argument)
{
    rf::core::Camera camera = unit_camera();
    camera.half_extent_y = 0.0f;
    rf::core::CameraMatrices matrices = sentinel_matrices();

    EXPECT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);

    camera.half_extent_y = -0.0f;
    EXPECT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);
}

TEST(CameraMatrices, zero_viewport_extent_is_invalid_argument)
{
    rf::core::CameraMatrices matrices = sentinel_matrices();

    rf::core::Camera width_zero = unit_camera();
    width_zero.viewport_width = 0;
    width_zero.viewport_height = 1;
    EXPECT_EQ(rf::core::camera_matrices(width_zero, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);

    rf::core::Camera height_zero = unit_camera();
    height_zero.viewport_width = 1;
    height_zero.viewport_height = 0;
    EXPECT_EQ(rf::core::camera_matrices(height_zero, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);

    rf::core::Camera both_zero = unit_camera();
    both_zero.viewport_width = 0;
    both_zero.viewport_height = 0;
    both_zero.viewport_x = 4;
    both_zero.viewport_y = 5;
    EXPECT_EQ(rf::core::camera_matrices(both_zero, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);
}

TEST(CameraMatrices, aspect_zero_is_checked_before_the_other_rejections)
{
    rf::core::Camera camera{};
    camera.aspect = 0.0f;
    camera.half_extent_y = 0.0f;
    camera.viewport_width = 0;
    camera.viewport_height = 0;
    rf::core::CameraMatrices matrices = sentinel_matrices();

    EXPECT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::InvalidArgument);
    expect_unchanged(matrices);
}

TEST(RenderScene, default_camera_is_zero)
{
    constexpr rf::core::RenderScene scene{};

    EXPECT_EQ(scene.camera.center_x, 0.0f);
    EXPECT_EQ(scene.camera.center_y, 0.0f);
    EXPECT_EQ(scene.camera.half_extent_y, 0.0f);
    EXPECT_EQ(scene.camera.aspect, 0.0f);
    EXPECT_FALSE(std::signbit(scene.camera.center_x));
    EXPECT_FALSE(std::signbit(scene.camera.half_extent_y));
    EXPECT_EQ(scene.camera.viewport_x, 0u);
    EXPECT_EQ(scene.camera.viewport_y, 0u);
    EXPECT_EQ(scene.camera.viewport_width, 0u);
    EXPECT_EQ(scene.camera.viewport_height, 0u);
    EXPECT_EQ(scene.camera.clear_r, 0.0f);
    EXPECT_EQ(scene.camera.clear_g, 0.0f);
    EXPECT_EQ(scene.camera.clear_b, 0.0f);
    EXPECT_EQ(scene.camera.clear_a, 0.0f);
    EXPECT_EQ(scene.positions, nullptr);
    EXPECT_EQ(scene.sizes, nullptr);
    EXPECT_EQ(scene.rotations, nullptr);
    EXPECT_EQ(scene.uvs, nullptr);
    EXPECT_EQ(scene.colors, nullptr);
    EXPECT_EQ(scene.batch_keys, nullptr);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(scene.sprite_capacity, 0u);
    EXPECT_EQ(scene.materials, nullptr);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(scene.material_capacity, 0u);

    rf::core::RenderScene defaulted;
    EXPECT_EQ(defaulted.camera.center_x, 0.0f);
    EXPECT_EQ(defaulted.camera.viewport_width, 0u);
    EXPECT_EQ(defaulted.camera.clear_a, 0.0f);
    EXPECT_EQ(defaulted.positions, nullptr);
    EXPECT_EQ(defaulted.batch_keys, nullptr);
    EXPECT_EQ(defaulted.materials, nullptr);
}

TEST(RenderScene, fill_does_not_write_camera)
{
    rf::core::Camera camera = unit_camera();
    camera.center_x = 3.0f;
    camera.viewport_x = 9;

    rf::core::SpritePosition positions[1]{};
    rf::core::SpriteSize sizes[1]{};
    rf::core::SpriteRotation rotations[1]{};
    rf::core::SpriteUv uvs[1]{};
    rf::core::SpriteColor colors[1]{};
    rf::core::SpriteBatchKey keys[1]{};
    rf::core::SpriteInstance sprite{};
    sprite.x = -0.0f;

    rf::core::MaterialDesc material_storage{};
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{1, 1};
    rf::core::MaterialHandle handle{4, 5};

    rf::core::RenderScene scene{};
    scene.camera = camera;
    scene.positions = positions;
    scene.sizes = sizes;
    scene.rotations = rotations;
    scene.uvs = uvs;
    scene.colors = colors;
    scene.batch_keys = keys;
    scene.sprite_capacity = 1;
    scene.materials = &material_storage;
    scene.material_capacity = 1;

    ASSERT_EQ(rf::core::fill_sprites(scene, &sprite, 1), rf::core::EStatus::Ok);
    EXPECT_EQ(scene.camera.center_x, 3.0f);
    EXPECT_EQ(scene.camera.viewport_x, 9u);
    EXPECT_EQ(scene.camera.clear_a, camera.clear_a);
    EXPECT_TRUE(std::signbit(positions[0].x));

    ASSERT_EQ(rf::core::fill_materials(scene, &material, 1, &handle), rf::core::EStatus::Ok);
    EXPECT_EQ(scene.camera.center_x, 3.0f);
    EXPECT_EQ(scene.camera.viewport_x, 9u);
    EXPECT_EQ(scene.sprite_count, 1u);
    EXPECT_EQ(scene.material_count, 1u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{0, 1}));

    EXPECT_EQ(rf::core::fill_sprites(scene, &sprite, 2), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(scene.camera.center_x, 3.0f);
    EXPECT_EQ(scene.sprite_count, 1u);

    material.normal = rf::core::TextureHandle{};
    EXPECT_EQ(rf::core::fill_materials(scene, &material, 1, &handle),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.camera.center_x, 3.0f);
    EXPECT_EQ(scene.material_count, 1u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{0, 1}));
}
