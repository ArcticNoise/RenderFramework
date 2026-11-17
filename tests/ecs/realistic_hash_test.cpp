#include <ecs/ecs.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <numbers>
#include <rf/ecs/extract.hpp>
#include <rf/ecs/sprite_renderer.hpp>
#include <rf/rf.hpp>
#include <vector>

namespace
{
    constexpr std::uint32_t k_sprites = 100000;
    constexpr std::uint32_t k_viewport_width = 1920;
    constexpr std::uint32_t k_viewport_height = 1080;
    constexpr std::uint32_t k_materials = 32;
    constexpr std::uint32_t k_layers = 8;
    constexpr std::uint32_t k_opaque = 16;
    constexpr std::uint32_t k_seed = 0x6D2B79F5u;
    constexpr std::uint32_t k_point_axis = 8;
    constexpr float k_half_extent_y = 540.0f;
    constexpr std::uint32_t k_tiles_x =
        (k_viewport_width + rf::core::k_tile_size - 1u) / rf::core::k_tile_size;
    constexpr std::uint32_t k_tiles_y =
        (k_viewport_height + rf::core::k_tile_size - 1u) / rf::core::k_tile_size;

    struct Rng
    {
        std::uint32_t state;

        std::uint32_t next()
        {
            std::uint32_t x = state;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            state = x;
            return x;
        }
    };

    std::uint32_t grid_columns(std::uint32_t count)
    {
        std::uint32_t columns = 1u;

        while (columns < count)
        {
            const std::uint64_t span =
                static_cast<std::uint64_t>(columns) * static_cast<std::uint64_t>(columns);

            if (span > std::numeric_limits<std::uint64_t>::max() / 9ull)
            {
                break;
            }

            if (span * 9ull >= static_cast<std::uint64_t>(count) * 16ull)
            {
                break;
            }

            ++columns;
        }

        return columns;
    }

    rf::ecs::SpriteRenderer sprite_at(std::uint32_t index, std::uint32_t count)
    {
        const std::uint32_t columns = grid_columns(count);
        const std::uint32_t rows = (count + columns - 1u) / columns;
        const float half_x = k_half_extent_y * (static_cast<float>(k_viewport_width) /
                                                static_cast<float>(k_viewport_height));
        const float cell_x = (half_x * 2.0f) / static_cast<float>(columns);
        const float cell_y = (k_half_extent_y * 2.0f) / static_cast<float>(rows);
        const std::uint32_t column = index % columns;
        const std::uint32_t row = index / columns;
        rf::ecs::SpriteRenderer sprite{};
        sprite.x = -half_x + (static_cast<float>(column) + 0.5f) * cell_x;
        sprite.y = -k_half_extent_y + (static_cast<float>(row) + 0.5f) * cell_y;
        sprite.scale_x = 1.0f;
        sprite.scale_y = 1.0f;
        sprite.width = cell_x * 0.5f;
        sprite.height = cell_y * 0.5f;
        sprite.uv_rect[2] = 1.0f;
        sprite.uv_rect[3] = 1.0f;
        sprite.color[0] = 1.0f;
        sprite.color[1] = 1.0f;
        sprite.color[2] = 1.0f;
        sprite.color[3] = 1.0f;
        sprite.material = rf::core::MaterialHandle{index % 8u, 1u};
        return sprite;
    }

    void build_realistic(std::vector<rf::ecs::SpriteRenderer>& sprites)
    {
        sprites.resize(k_sprites);
        Rng rng{k_seed};
        const float radians_per_degree = std::numbers::pi_v<float> / 180.0f;

        for (std::uint32_t index = 0; index < k_sprites; ++index)
        {
            rf::ecs::SpriteRenderer sprite = sprite_at(index, k_sprites);
            const std::uint32_t material = rng.next() % k_materials;
            const std::uint32_t layer = rng.next() % k_layers;
            const std::uint32_t word = rng.next();
            sprite.material = rf::core::MaterialHandle{material, 1u};
            sprite.layer = layer;

            if ((word & 1u) == 0u)
            {
                sprite.rotation = 0.0f;
            }
            else
            {
                const std::uint32_t degrees = (word % 359u) + 1u;
                sprite.rotation = static_cast<float>(degrees) * radians_per_degree;
            }

            sprites[index] = sprite;
        }

        for (std::uint32_t index = k_sprites; index > 1u; --index)
        {
            const std::uint32_t slot = rng.next() % index;
            rf::ecs::SpriteRenderer swapped = sprites[index - 1u];
            sprites[index - 1u] = sprites[slot];
            sprites[slot] = swapped;
        }
    }

    rf::core::Light directional_light()
    {
        rf::core::Light light{};
        light.type = rf::core::ELightType::Directional;
        light.direction_y = -1.0f;
        light.color_r = 1.0f;
        light.color_g = 1.0f;
        light.color_b = 1.0f;
        light.intensity = 1.0f;
        return light;
    }

    rf::core::Light point_light(std::uint32_t index)
    {
        const std::uint32_t column = index % k_point_axis;
        const std::uint32_t row = index / k_point_axis;
        const float half_x = k_half_extent_y * (static_cast<float>(k_viewport_width) /
                                                static_cast<float>(k_viewport_height));
        const float cell_x = (half_x * 2.0f) / static_cast<float>(k_point_axis);
        const float cell_y = (k_half_extent_y * 2.0f) / static_cast<float>(k_point_axis);
        rf::core::Light light{};
        light.type = rf::core::ELightType::Point;
        light.position_x = -half_x + (static_cast<float>(column) + 0.5f) * cell_x;
        light.position_y = -k_half_extent_y + (static_cast<float>(row) + 0.5f) * cell_y;
        light.color_r = 1.0f;
        light.color_g = 1.0f;
        light.color_b = 1.0f;
        light.intensity = 1.0f + static_cast<float>(index) * 0.01f;
        light.range = 400.0f;
        light.tie = index + 1u;
        return light;
    }

    std::uint64_t hash_scene(std::uint32_t threads)
    {
        std::vector<rf::ecs::SpriteRenderer> sprites;
        build_realistic(sprites);
        ecs::WorldConfig config{};
        config.thread_count = 1;
        config.max_entities = k_sprites + 1u;
        ecs::World world(config);
        EXPECT_EQ(world.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
        EXPECT_EQ(world.build(), ecs::EStatus::Ok);

        for (const rf::ecs::SpriteRenderer& sprite : sprites)
        {
            const ecs::Entity entity = world.create();
            EXPECT_FALSE(entity.is_null());
            EXPECT_EQ(world.add<rf::ecs::SpriteRenderer>(entity, sprite), ecs::EStatus::Ok);
        }

        std::vector<rf::core::SpritePosition> positions(k_sprites);
        std::vector<rf::core::SpriteSize> sizes(k_sprites);
        std::vector<rf::core::SpriteRotation> rotations(k_sprites);
        std::vector<rf::core::SpriteUv> uvs(k_sprites);
        std::vector<rf::core::SpriteColor> colors(k_sprites);
        std::vector<rf::core::SpriteBatchKey> keys(k_sprites);
        std::vector<rf::core::MaterialDesc> materials(k_materials);
        std::vector<rf::core::MaterialHandle> handles(k_materials);
        std::vector<rf::core::Light> lights(static_cast<std::size_t>(k_point_axis * k_point_axis) +
                                            1u);
        std::vector<rf::core::DrawSpritesCommand> draws(k_layers * k_materials);
        std::vector<rf::core::GpuSpriteInstance> instances(k_sprites);
        std::vector<rf::core::LightTile> tiles(static_cast<std::size_t>(k_tiles_x) * k_tiles_y);

        rf::core::RenderScene scene{};
        scene.camera.half_extent_y = k_half_extent_y;
        scene.camera.aspect =
            static_cast<float>(k_viewport_width) / static_cast<float>(k_viewport_height);
        scene.camera.viewport_width = k_viewport_width;
        scene.camera.viewport_height = k_viewport_height;
        scene.positions = positions.data();
        scene.sizes = sizes.data();
        scene.rotations = rotations.data();
        scene.uvs = uvs.data();
        scene.colors = colors.data();
        scene.batch_keys = keys.data();
        scene.sprite_capacity = k_sprites;
        scene.materials = materials.data();
        scene.material_capacity = k_materials;
        scene.lights = lights.data();
        scene.light_capacity = static_cast<std::uint32_t>(lights.size());

        for (std::uint32_t index = 0; index < k_materials; ++index)
        {
            materials[index].albedo = rf::core::TextureHandle{index, 1u};
            materials[index].normal = rf::core::TextureHandle{k_materials + index, 1u};
            materials[index].blend =
                index >= k_opaque ? rf::core::EBlendMode::Alpha : rf::core::EBlendMode::Opaque;
        }

        EXPECT_EQ(rf::core::fill_materials(scene, materials.data(), k_materials, handles.data()),
                  rf::core::EStatus::Ok);
        lights[0] = directional_light();

        for (std::uint32_t index = 0; index < k_point_axis * k_point_axis; ++index)
        {
            lights[index + 1u] = point_light(index);
        }

        scene.light_count = static_cast<std::uint32_t>(lights.size());
        EXPECT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
        EXPECT_EQ(scene.sprite_count, k_sprites);

        rf::core::CommandStream stream{};
        stream.draws = draws.data();
        stream.draw_capacity = static_cast<std::uint32_t>(draws.size());
        stream.instances = instances.data();
        stream.instance_capacity = k_sprites;
        stream.tiles = tiles.data();
        stream.tile_capacity = static_cast<std::uint32_t>(tiles.size());
        stream.materials = materials.data();
        stream.material_count = scene.material_count;
        EXPECT_EQ(rf::core::build_commands(scene, rf::core::BuildDesc{threads}, stream),
                  rf::core::EStatus::Ok);
        return stream.command_hash();
    }
} // namespace

TEST(RealisticScene, command_hash_is_stable_across_threads)
{
    const std::uint64_t one = hash_scene(1u);
    const std::uint64_t four = hash_scene(4u);
    EXPECT_EQ(one, four);
    EXPECT_EQ(one, 0x016df468a5e17436ull);
}
