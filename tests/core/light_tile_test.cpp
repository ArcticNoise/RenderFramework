#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <rf/rf.hpp>
#include <type_traits>
#include <vector>

static_assert(std::is_trivially_copyable_v<rf::core::LightTile>);
static_assert(std::is_trivially_destructible_v<rf::core::LightTile>);
static_assert(rf::core::k_tile_size == 128u);
static_assert(rf::core::k_max_lights_per_tile == 16u);
static_assert(rf::core::k_max_directional_lights == 4u);
static_assert(rf::core::k_max_lights == 256u);

namespace
{
    rf::core::Camera view_camera(std::uint32_t width, std::uint32_t height, float aspect)
    {
        rf::core::Camera camera{};
        camera.half_extent_y = 1.0f;
        camera.aspect = aspect;
        camera.viewport_width = width;
        camera.viewport_height = height;
        return camera;
    }

    rf::core::Light point_at(float x, float y, float range, float intensity, std::uint32_t tie)
    {
        rf::core::Light light{};
        light.type = rf::core::ELightType::Point;
        light.position_x = x;
        light.position_y = y;
        light.range = range;
        light.intensity = intensity;
        light.tie = tie;
        return light;
    }

    rf::core::Light spot_at(float x, float y, float dir_x, float dir_y, float range, float outer)
    {
        rf::core::Light light{};
        light.type = rf::core::ELightType::Spot;
        light.position_x = x;
        light.position_y = y;
        light.direction_x = dir_x;
        light.direction_y = dir_y;
        light.range = range;
        light.intensity = 1.0f;
        light.outer_angle = outer;
        return light;
    }

    struct GridBuf
    {
        rf::core::RenderScene scene{};
        std::vector<rf::core::Light> lights;
        std::vector<rf::core::LightTile> tiles;
        std::vector<rf::core::DrawSpritesCommand> draws;
        std::vector<rf::core::GpuSpriteInstance> instances;
        rf::core::CommandStream stream{};

        explicit GridBuf(std::uint32_t tile_capacity)
        {
            tiles.assign(tile_capacity, rf::core::LightTile{});
            draws.resize(1);
            instances.resize(1);
            stream.tiles = tiles.empty() ? nullptr : tiles.data();
            stream.tile_capacity = tile_capacity;
            stream.draws = draws.data();
            stream.draw_capacity = 1;
            stream.instances = instances.data();
            stream.instance_capacity = 1;
        }

        void bind_lights()
        {
            scene.lights = lights.empty() ? nullptr : lights.data();
            scene.light_count = static_cast<std::uint32_t>(lights.size());
            scene.light_capacity = scene.light_count;
        }

        rf::core::EStatus build()
        {
            bind_lights();
            rf::core::BuildDesc desc{};
            desc.thread_count = 1;
            return rf::core::build_commands(scene, desc, stream);
        }
    };

    void mark(rf::core::CommandStream& stream)
    {
        stream.clear_r = 3.0f;
        stream.draw_count = 21;
        stream.instance_count = 22;
        stream.stats.clipped_lights = 25;
        stream.stats.ranges_used = 26;
        stream.light_count = 8;
        stream.tile_count = 9;
        stream.tiles_x = 10;
        stream.tiles_y = 11;
    }

    bool contains(const rf::core::LightTile& tile, std::uint32_t index)
    {
        for (std::uint32_t slot = 0; slot < tile.count; ++slot)
        {
            if (tile.indices[slot] == index)
            {
                return true;
            }
        }

        return false;
    }
} // namespace

TEST(LightTile, zero_lights_leave_the_grid_empty)
{
    GridBuf storage(0);
    storage.scene.camera = view_camera(1, 1, 1.0f);
    mark(storage.stream);
    const rf::core::CommandStream before = storage.stream;
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.lights, nullptr);
    EXPECT_EQ(storage.stream.light_count, 0u);
    EXPECT_EQ(storage.stream.tile_count, 0u);
    EXPECT_EQ(storage.stream.tiles_x, 0u);
    EXPECT_EQ(storage.stream.tiles_y, 0u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
    EXPECT_EQ(storage.stream.tile_capacity, 0u);
    EXPECT_EQ(storage.stream.tiles, before.tiles);
    rf::core::Camera empty{};
    empty.half_extent_y = 1.0f;
    empty.aspect = 1.0f;
    empty.viewport_width = 1;
    empty.viewport_height = 1;
    rf::core::RenderScene bare{};
    bare.camera = empty;
    rf::core::CommandStream hashed{};
    rf::core::BuildDesc desc{};
    desc.thread_count = 1;
    ASSERT_EQ(rf::core::build_commands(bare, desc, hashed), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.command_hash(), hashed.command_hash());
}

TEST(LightTile, one_point_light_lands_in_its_tile)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);
    storage.lights.push_back(point_at(-0.25f, 0.0f, 0.2f, 1.0f, 4));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.lights, storage.lights.data());
    EXPECT_EQ(storage.stream.light_count, 1u);
    EXPECT_EQ(storage.stream.tiles_x, 1u);
    EXPECT_EQ(storage.stream.tiles_y, 1u);
    EXPECT_EQ(storage.stream.tile_count, 1u);
    EXPECT_EQ(storage.tiles[0].count, 1u);
    EXPECT_EQ(storage.tiles[0].indices[0], 0u);
    EXPECT_EQ(storage.tiles[0].indices[1], 0u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
}

TEST(LightTile, many_lights_under_the_cap_keep_input_order)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);

    for (std::uint32_t i = 0; i < 5; ++i)
    {
        storage.lights.push_back(point_at(0.0f, 0.0f, 1.0f, static_cast<float>(5 - i), i));
    }

    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.tiles[0].count, 5u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);

    for (std::uint32_t slot = 0; slot < 5; ++slot)
    {
        EXPECT_EQ(storage.tiles[0].indices[slot], slot);
    }
}

TEST(LightTile, overflow_keeps_the_brightest_and_the_lower_tie)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);

    for (std::uint32_t i = 0; i < 17; ++i)
    {
        storage.lights.push_back(point_at(0.0f, 0.0f, 1.0f, static_cast<float>(i + 1), 100u - i));
    }

    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.tiles[0].count, 16u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 1u);
    EXPECT_FALSE(contains(storage.tiles[0], 0u));

    for (std::uint32_t slot = 0; slot < 16; ++slot)
    {
        EXPECT_EQ(storage.tiles[0].indices[slot], slot + 1u);
    }
}

TEST(LightTile, equal_intensity_keeps_the_lower_tie_then_the_lower_index)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);

    for (std::uint32_t i = 0; i < 17; ++i)
    {
        storage.lights.push_back(point_at(0.0f, 0.0f, 1.0f, 1.0f, i));
    }

    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 1u);
    EXPECT_FALSE(contains(storage.tiles[0], 16u));
    EXPECT_EQ(storage.tiles[0].indices[0], 0u);
    EXPECT_EQ(storage.tiles[0].indices[15], 15u);

    GridBuf tied(1);
    tied.scene.camera = view_camera(128, 128, 1.0f);

    for (std::uint32_t i = 0; i < 17; ++i)
    {
        tied.lights.push_back(point_at(0.0f, 0.0f, 1.0f, 1.0f, 4));
    }

    ASSERT_EQ(tied.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(tied.stream.stats.clipped_lights, 1u);
    EXPECT_FALSE(contains(tied.tiles[0], 16u));
    EXPECT_EQ(tied.tiles[0].indices[0], 0u);
}

TEST(LightTile, a_light_on_the_shared_edge_is_in_both_tiles)
{
    GridBuf storage(2);
    storage.scene.camera = view_camera(256, 128, 2.0f);
    storage.lights.push_back(point_at(0.0f, 0.0f, 0.25f, 1.0f, 1));
    storage.lights.push_back(point_at(3.0f, 0.0f, 0.5f, 3.0f, 2));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.tiles_x, 2u);
    EXPECT_EQ(storage.stream.tiles_y, 1u);
    EXPECT_EQ(storage.stream.tile_count, 2u);
    EXPECT_TRUE(contains(storage.tiles[0], 0u));
    EXPECT_TRUE(contains(storage.tiles[1], 0u));
    EXPECT_FALSE(contains(storage.tiles[0], 1u));
    EXPECT_FALSE(contains(storage.tiles[1], 1u));
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
}

TEST(LightTile, range_touching_the_tile_edge_is_inside)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);
    storage.lights.push_back(point_at(1.5f, 0.0f, 0.5f, 1.0f, 1));
    storage.lights.push_back(point_at(1.6f, 0.0f, 0.5f, 1.0f, 2));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_TRUE(contains(storage.tiles[0], 0u));
    EXPECT_FALSE(contains(storage.tiles[0], 1u));
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
}

TEST(LightTile, spot_cones_include_the_forward_tile_only)
{
    GridBuf away(1);
    away.scene.camera = view_camera(128, 128, 1.0f);
    away.lights.push_back(spot_at(3.0f, 0.0f, 1.0f, 0.0f, 5.0f, 0.2f));
    ASSERT_EQ(away.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(away.tiles[0].count, 0u);
    EXPECT_EQ(away.stream.stats.clipped_lights, 0u);

    GridBuf toward(1);
    toward.scene.camera = view_camera(128, 128, 1.0f);
    toward.lights.push_back(spot_at(3.0f, 0.0f, -1.0f, 0.0f, 5.0f, 0.2f));
    ASSERT_EQ(toward.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(toward.tiles[0].count, 1u);
    EXPECT_EQ(toward.tiles[0].indices[0], 0u);

    GridBuf inside(2);
    inside.scene.camera = view_camera(256, 128, 2.0f);
    inside.lights.push_back(spot_at(0.0f, 0.0f, 1.0f, 0.0f, 0.2f, 0.3f));
    ASSERT_EQ(inside.build(), rf::core::EStatus::Ok);
    EXPECT_TRUE(contains(inside.tiles[0], 0u));
    EXPECT_TRUE(contains(inside.tiles[1], 0u));
}

TEST(LightTile, spot_cone_on_a_tile_edge_matches_deterministic_bits)
{
    // The cone ray sits on this tile's corner. libm sine is 0x3d7297a4 and
    // includes the tile. The polynomial sine is one ulp lower and misses it.
    const float angle = std::bit_cast<float>(0x3d72bc01u);
    float sine = 0.0f;
    float cosine = 0.0f;
    rf::core::deterministic_sincos(angle, sine, cosine);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(sine), 0x3d7297a3u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(cosine), 0x3f7f8cf5u);

    GridBuf storage(1);
    storage.scene.camera.center_x = std::bit_cast<float>(0x3f5f8cf3u);
    storage.scene.camera.center_y = std::bit_cast<float>(0x3e3ca5e8u);
    storage.scene.camera.half_extent_y = std::bit_cast<float>(0x3dffffffu);
    storage.scene.camera.aspect = std::bit_cast<float>(0x3f800001u);
    storage.scene.camera.viewport_width = 128;
    storage.scene.camera.viewport_height = 128;
    storage.lights.push_back(spot_at(0.0f, 0.0f, 1.0f, 0.0f, 2.0f, angle));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.tiles_x, 1u);
    EXPECT_EQ(storage.stream.tiles_y, 1u);
    EXPECT_EQ(storage.stream.tile_count, 1u);
    EXPECT_EQ(storage.tiles[0].count, 0u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
}

TEST(LightTile, a_drop_is_counted_once_when_the_light_stays_in_another_tile)
{
    GridBuf storage(2);
    storage.scene.camera = view_camera(256, 128, 2.0f);

    for (std::uint32_t i = 0; i < 16; ++i)
    {
        storage.lights.push_back(point_at(-1.0f, 0.0f, 0.4f, 2.0f, i));
    }

    storage.lights.push_back(point_at(-1.0f, 0.0f, 3.0f, 0.1f, 50));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 1u);
    EXPECT_FALSE(contains(storage.tiles[0], 16u));
    EXPECT_TRUE(contains(storage.tiles[1], 16u));
    EXPECT_EQ(storage.tiles[0].count, 16u);
    EXPECT_EQ(storage.tiles[1].count, 1u);
}

TEST(LightTile, ambient_and_directional_are_not_tile_entries)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);
    rf::core::Light ambient{};
    ambient.type = rf::core::ELightType::Ambient;
    ambient.color_r = 0.2f;
    ambient.intensity = 1.0f;
    rf::core::Light directional{};
    directional.type = rf::core::ELightType::Directional;
    directional.direction_y = -1.0f;
    directional.intensity = 1.0f;
    storage.lights.push_back(ambient);
    storage.lights.push_back(directional);
    storage.lights.push_back(point_at(0.0f, 0.0f, 1.0f, 1.0f, 3));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.tiles[0].count, 1u);
    EXPECT_EQ(storage.tiles[0].indices[0], 2u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
    EXPECT_EQ(storage.stream.light_count, 3u);
}

TEST(LightTile, viewport_edges_choose_the_grid)
{
    GridBuf one(4);
    one.scene.camera = view_camera(128, 128, 1.0f);
    one.lights.push_back(point_at(0.0f, 0.0f, 4.0f, 1.0f, 1));
    ASSERT_EQ(one.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(one.stream.tiles_x, 1u);
    EXPECT_EQ(one.stream.tiles_y, 1u);

    GridBuf two(4);
    two.scene.camera = view_camera(129, 128, 129.0f / 128.0f);
    two.lights.push_back(point_at(0.0f, 0.0f, 8.0f, 1.0f, 1));
    ASSERT_EQ(two.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(two.stream.tiles_x, 2u);
    EXPECT_EQ(two.stream.tiles_y, 1u);
    EXPECT_EQ(two.stream.tile_count, 2u);
    EXPECT_EQ(two.tiles[0].count, 1u);
    EXPECT_EQ(two.tiles[1].count, 1u);
}

TEST(LightTile, a_negative_aspect_still_uses_the_closed_world_box)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, -1.0f);
    storage.lights.push_back(point_at(0.5f, 0.0f, 0.1f, 1.0f, 1));
    storage.lights.push_back(point_at(2.0f, 0.0f, 0.1f, 1.0f, 2));
    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_TRUE(contains(storage.tiles[0], 0u));
    EXPECT_FALSE(contains(storage.tiles[0], 1u));
}

TEST(LightTile, full_list_keeps_sixteen_and_counts_the_rest)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);
    storage.lights.resize(rf::core::k_max_lights);

    for (std::uint32_t i = 0; i < rf::core::k_max_lights; ++i)
    {
        storage.lights[i] = point_at(0.0f, 0.0f, 1.0f, static_cast<float>(i + 1), i);
    }

    ASSERT_EQ(storage.build(), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.tiles[0].count, 16u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 240u);
    EXPECT_EQ(storage.tiles[0].indices[0], 240u);
    EXPECT_EQ(storage.tiles[0].indices[15], 255u);
}

TEST(LightTile, rejected_lights_leave_the_stream_unchanged)
{
    GridBuf storage(1);
    storage.scene.camera = view_camera(128, 128, 1.0f);
    storage.lights.push_back(point_at(0.0f, 0.0f, 1.0f, 1.0f, 1));
    storage.bind_lights();
    storage.scene.light_capacity = 0;
    mark(storage.stream);
    const rf::core::CommandStream before = storage.stream;
    rf::core::BuildDesc desc{};
    desc.thread_count = 1;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    storage.scene.light_capacity = 1;
    storage.lights[0].type = static_cast<rf::core::ELightType>(0);
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    storage.lights[0] = point_at(0.0f, 0.0f, 0.0f, 1.0f, 1);
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    storage.lights[0] = spot_at(0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.4f);
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);

    storage.lights[0] = spot_at(0.0f, 0.0f, 0.0f, -1.0f, 1.0f, 0.2f);
    storage.lights[0].inner_angle = 0.5f;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    storage.lights[0].position_x = std::numeric_limits<float>::infinity();
    storage.lights[0].inner_angle = 0.0f;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);

    rf::core::Light directions[5] = {};

    for (rf::core::Light& light : directions)
    {
        light.type = rf::core::ELightType::Directional;
        light.direction_y = -1.0f;
        light.intensity = 1.0f;
    }

    storage.scene.lights = directions;
    storage.scene.light_count = 5;
    storage.scene.light_capacity = 5;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    rf::core::Light ambients[2] = {};
    ambients[0].type = rf::core::ELightType::Ambient;
    ambients[0].intensity = 1.0f;
    ambients[1] = ambients[0];
    storage.scene.lights = ambients;
    storage.scene.light_count = 2;
    storage.scene.light_capacity = 2;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    storage.scene.lights = nullptr;
    storage.scene.light_count = 1;
    storage.scene.light_capacity = 1;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);

    rf::core::Light one = point_at(0.0f, 0.0f, 1.0f, 1.0f, 1);
    storage.scene.lights = &one;
    storage.scene.light_count = 257;
    storage.scene.light_capacity = 257;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(std::memcmp(&before, &storage.stream, sizeof(before)), 0);

    storage.scene.light_count = 1;
    storage.scene.light_capacity = 1;
    storage.stream.tile_capacity = 0;
    storage.stream.tiles = nullptr;
    mark(storage.stream);
    const rf::core::CommandStream missing = storage.stream;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(std::memcmp(&missing, &storage.stream, sizeof(missing)), 0);

    rf::core::LightTile slot{};
    storage.stream.tiles = &slot;
    storage.stream.tile_capacity = 1;
    storage.lights[0].type = static_cast<rf::core::ELightType>(0);
    storage.scene.lights = storage.lights.data();
    storage.scene.light_count = 1;
    storage.scene.light_capacity = 1;
    mark(storage.stream);
    const rf::core::CommandStream bad_first = storage.stream;
    EXPECT_EQ(rf::core::build_commands(storage.scene, desc, storage.stream),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(std::memcmp(&bad_first, &storage.stream, sizeof(bad_first)), 0);
}

TEST(LightTile, two_builds_match_at_one_thread_and_at_n_threads)
{
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{0, 1};
    material.blend = rf::core::EBlendMode::Opaque;
    std::vector<rf::core::SpriteInstance> sprites(9);

    for (std::uint32_t i = 0; i < sprites.size(); ++i)
    {
        sprites[i].x = static_cast<float>(i);
        sprites[i].scale_x = 1.0f;
        sprites[i].scale_y = 1.0f;
        sprites[i].width = 1.0f;
        sprites[i].height = 1.0f;
        sprites[i].material = rf::core::MaterialHandle{0, 1};
        sprites[i].entity_index = i + 1;
    }

    rf::core::Light lights[3] = {};
    lights[0] = point_at(-0.2f, 0.1f, 1.5f, 2.0f, 7);
    lights[1] = spot_at(0.4f, -0.3f, 0.0f, -1.0f, 2.0f, 0.8f);
    lights[1].inner_angle = 0.2f;
    lights[1].tie = 3;
    lights[2] = point_at(4.0f, 4.0f, 0.25f, 9.0f, 1);

    auto build_at = [&](std::uint32_t threads,
                        std::vector<rf::core::LightTile>& tiles,
                        std::vector<rf::core::DrawSpritesCommand>& draws,
                        std::vector<rf::core::GpuSpriteInstance>& instances,
                        rf::core::CommandStream& stream)
    {
        rf::core::RenderScene scene{};
        scene.camera = view_camera(256, 128, 2.0f);
        std::vector<rf::core::SpritePosition> positions(sprites.size());
        std::vector<rf::core::SpriteSize> sizes(sprites.size());
        std::vector<rf::core::SpriteRotation> rotations(sprites.size());
        std::vector<rf::core::SpriteUv> uvs(sprites.size());
        std::vector<rf::core::SpriteColor> colors(sprites.size());
        std::vector<rf::core::SpriteBatchKey> keys(sprites.size());
        scene.positions = positions.data();
        scene.sizes = sizes.data();
        scene.rotations = rotations.data();
        scene.uvs = uvs.data();
        scene.colors = colors.data();
        scene.batch_keys = keys.data();
        scene.sprite_capacity = static_cast<std::uint32_t>(sprites.size());
        ASSERT_EQ(rf::core::fill_sprites(scene, sprites.data(), scene.sprite_capacity),
                  rf::core::EStatus::Ok);
        scene.materials = &material;
        scene.material_count = 1;
        scene.material_capacity = 1;
        scene.lights = lights;
        scene.light_count = 3;
        scene.light_capacity = 3;
        stream = {};
        stream.draws = draws.data();
        stream.draw_capacity = static_cast<std::uint32_t>(draws.size());
        stream.instances = instances.data();
        stream.instance_capacity = static_cast<std::uint32_t>(instances.size());
        stream.tiles = tiles.data();
        stream.tile_capacity = static_cast<std::uint32_t>(tiles.size());
        rf::core::BuildDesc desc{};
        desc.thread_count = threads;
        ASSERT_EQ(rf::core::build_commands(scene, desc, stream), rf::core::EStatus::Ok);
    };

    std::vector<rf::core::LightTile> first_tiles(4);
    std::vector<rf::core::LightTile> second_tiles(4);
    std::vector<rf::core::DrawSpritesCommand> draws_a(4);
    std::vector<rf::core::DrawSpritesCommand> draws_b(4);
    std::vector<rf::core::GpuSpriteInstance> instances_a(9);
    std::vector<rf::core::GpuSpriteInstance> instances_b(9);
    rf::core::CommandStream first{};
    rf::core::CommandStream second{};
    build_at(1, first_tiles, draws_a, instances_a, first);
    std::vector<char> scratch(1 << 16, 1);
    build_at(8, second_tiles, draws_b, instances_b, second);
    EXPECT_EQ(first.stats.ranges_used, 1u);
    EXPECT_EQ(second.stats.ranges_used, 8u);
    EXPECT_EQ(first.tile_count, second.tile_count);
    EXPECT_EQ(first.tiles_x, second.tiles_x);
    EXPECT_EQ(first.tiles_y, second.tiles_y);
    EXPECT_EQ(first.stats.clipped_lights, second.stats.clipped_lights);
    ASSERT_EQ(first.tile_count, 2u);

    for (std::uint32_t tile = 0; tile < first.tile_count; ++tile)
    {
        EXPECT_EQ(first_tiles[tile].count, second_tiles[tile].count);

        for (std::uint32_t slot = 0; slot < rf::core::k_max_lights_per_tile; ++slot)
        {
            EXPECT_EQ(first_tiles[tile].indices[slot], second_tiles[tile].indices[slot]);
        }
    }

    EXPECT_EQ(first.command_hash(), second.command_hash());
    const std::uint64_t hash = first.command_hash();
    first_tiles[0].indices[0] ^= 1u;
    EXPECT_NE(first.command_hash(), hash);
    first_tiles[0].indices[0] ^= 1u;
    EXPECT_EQ(first.command_hash(), hash);
    static_cast<void>(scratch);
}
