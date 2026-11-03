#include <ecs/ecs.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <rf/ecs/extract_sprites.hpp>
#include <rf/rf.hpp>
#include <type_traits>
#include <vector>

static_assert(std::is_trivially_copyable_v<rf::ecs::SpriteRenderer>);
static_assert(std::is_trivially_destructible_v<rf::ecs::SpriteRenderer>);
static_assert(std::is_trivially_copyable_v<rf::ecs::SceneBinding>);
static_assert(std::is_trivially_destructible_v<rf::ecs::SceneBinding>);
static_assert(ecs::ComponentTraits<rf::ecs::SpriteRenderer>::flags() == ecs::EComponentFlags::None);
static_assert(ecs::ComponentTraits<rf::ecs::SceneBinding>::flags() ==
              ecs::EComponentFlags::Singleton);
static_assert(rf::ecs::ExtractSprites::phase == ecs::EPhase::Late);
static_assert(std::is_same_v<rf::ecs::ExtractSprites::Reads,
                             ecs::Reads<rf::ecs::SpriteRenderer, rf::ecs::SceneBinding>>);
static_assert(std::is_same_v<rf::ecs::ExtractSprites::Writes, ecs::Writes<>>);
static_assert(std::is_same_v<rf::ecs::ExtractSprites::Excludes, ecs::Excludes<>>);
static_assert(std::is_same_v<rf::ecs::ExtractSprites::DependsOn, ecs::DependsOn<>>);

struct ExtractTag
{
    std::uint32_t value;
};
ECS_COMPONENT(ExtractTag);

namespace
{
    struct StampSpriteX
    {
        ECS_SYSTEM(StampSpriteX, ecs::EPhase::Update);

        using Writes = ecs::Writes<rf::ecs::SpriteRenderer>;

        void update(ecs::SystemContext& ctx)
        {
            ctx.each(
                [](ecs::Entity, rf::ecs::SpriteRenderer& sprite)
                {
                    sprite.x = 8.0f;
                });
        }
    };

    struct Ez;

    struct Ea
    {
        ECS_SYSTEM(Ea, ecs::EPhase::Late);

        using DependsOn = ecs::DependsOn<Ez>;

        void update(ecs::SystemContext&)
        {
        }
    };

    struct Ez
    {
        ECS_SYSTEM(Ez, ecs::EPhase::Late);

        using DependsOn = ecs::DependsOn<Ea>;

        void update(ecs::SystemContext&)
        {
        }
    };

    rf::core::Camera empty_camera()
    {
        rf::core::Camera camera{};
        camera.half_extent_y = 1.0f;
        camera.aspect = 1.0f;
        camera.viewport_width = 1;
        camera.viewport_height = 1;
        return camera;
    }

    rf::core::MaterialDesc material(rf::core::EBlendMode blend)
    {
        rf::core::MaterialDesc desc{};
        desc.albedo = rf::core::TextureHandle{3, 1};
        desc.normal = rf::core::TextureHandle{4, 1};
        desc.blend = blend;
        return desc;
    }

    rf::ecs::SpriteRenderer make_sprite(float x, std::uint32_t layer, std::uint32_t material_index)
    {
        rf::ecs::SpriteRenderer sprite{};
        sprite.x = x;
        sprite.y = -2.0f;
        sprite.rotation = 0.25f;
        sprite.scale_x = 2.0f;
        sprite.scale_y = 3.0f;
        sprite.width = 4.0f;
        sprite.height = 5.0f;
        sprite.uv_rect[2] = 1.0f;
        sprite.uv_rect[3] = 0.5f;
        sprite.color[0] = 0.25f;
        sprite.color[1] = 0.5f;
        sprite.color[2] = 0.75f;
        sprite.color[3] = 1.0f;
        sprite.layer = layer;
        sprite.material = rf::core::MaterialHandle{material_index, 1};
        return sprite;
    }

    rf::core::SpriteInstance as_instance(const rf::ecs::SpriteRenderer& sprite, ecs::Entity entity)
    {
        rf::core::SpriteInstance instance{};
        instance.x = sprite.x;
        instance.y = sprite.y;
        instance.rotation = sprite.rotation;
        instance.scale_x = sprite.scale_x;
        instance.scale_y = sprite.scale_y;
        instance.width = sprite.width;
        instance.height = sprite.height;
        instance.uv_rect[0] = sprite.uv_rect[0];
        instance.uv_rect[1] = sprite.uv_rect[1];
        instance.uv_rect[2] = sprite.uv_rect[2];
        instance.uv_rect[3] = sprite.uv_rect[3];
        instance.color[0] = sprite.color[0];
        instance.color[1] = sprite.color[1];
        instance.color[2] = sprite.color[2];
        instance.color[3] = sprite.color[3];
        instance.layer = sprite.layer;
        instance.material = sprite.material;
        instance.entity_index = entity.index;
        instance.entity_generation = entity.generation;
        return instance;
    }

    bool identity_less(const rf::core::SpriteInstance& left, const rf::core::SpriteInstance& right)
    {
        if (left.entity_index != right.entity_index)
        {
            return left.entity_index < right.entity_index;
        }

        return left.entity_generation < right.entity_generation;
    }

    ecs::World make_world(std::uint32_t threads)
    {
        ecs::WorldConfig config{};
        config.thread_count = threads;
        return ecs::World(config);
    }

    ecs::EStatus register_extraction(ecs::World& world, bool with_stamp)
    {
        const ecs::EStatus sprite = world.register_component<rf::ecs::SpriteRenderer>();

        if (sprite != ecs::EStatus::Ok)
        {
            return sprite;
        }

        const ecs::EStatus binding = world.register_component<rf::ecs::SceneBinding>();

        if (binding != ecs::EStatus::Ok)
        {
            return binding;
        }

        if (with_stamp)
        {
            const ecs::EStatus stamp = world.register_system<StampSpriteX>();

            if (stamp != ecs::EStatus::Ok)
            {
                return stamp;
            }
        }

        return world.register_system<rf::ecs::ExtractSprites>();
    }

    ecs::Entity add_sprite(ecs::World& world, const rf::ecs::SpriteRenderer& sprite)
    {
        const ecs::Entity entity = world.create();
        EXPECT_FALSE(entity.is_null());
        EXPECT_NE(entity.index, 0u);
        EXPECT_EQ(world.add<rf::ecs::SpriteRenderer>(entity, sprite), ecs::EStatus::Ok);
        return entity;
    }

    void bind_storage(rf::core::RenderScene& scene,
                      std::vector<rf::core::SpriteInstance>& sprites,
                      std::uint32_t capacity,
                      std::vector<rf::core::MaterialDesc>& materials)
    {
        sprites.assign(capacity, {});
        scene.sprites = sprites.empty() ? nullptr : sprites.data();
        scene.sprite_capacity = capacity;
        scene.sprite_count = 0;
        scene.camera = empty_camera();
        scene.materials = materials.empty() ? nullptr : materials.data();
        scene.material_count = static_cast<std::uint32_t>(materials.size());
        scene.material_capacity = scene.material_count;
    }

    std::uint64_t command_hash_of(const rf::core::RenderScene& scene)
    {
        std::vector<rf::core::DrawSpritesCommand> draws(scene.sprite_count);
        std::vector<rf::core::GpuSpriteInstance> instances(scene.sprite_count);
        rf::core::CommandStream stream{};
        stream.draws = draws.empty() ? nullptr : draws.data();
        stream.draw_capacity = static_cast<std::uint32_t>(draws.size());
        stream.instances = instances.empty() ? nullptr : instances.data();
        stream.instance_capacity = static_cast<std::uint32_t>(instances.size());
        EXPECT_EQ(rf::core::build_commands(scene, rf::core::BuildDesc{1}, stream),
                  rf::core::EStatus::Ok);
        return stream.command_hash();
    }

    std::uint64_t empty_scene_hash()
    {
        rf::core::RenderScene scene{};
        scene.camera = empty_camera();
        return command_hash_of(scene);
    }

    bool expect_sprites(const rf::core::RenderScene& scene,
                        const std::vector<rf::core::SpriteInstance>& expected)
    {
        if (scene.sprite_count != expected.size())
        {
            EXPECT_EQ(scene.sprite_count, expected.size());
            return false;
        }

        bool same = true;

        for (std::uint32_t i = 0; i < scene.sprite_count; ++i)
        {
            if (std::memcmp(&scene.sprites[i], &expected[i], sizeof(expected[i])) != 0)
            {
                same = false;
                EXPECT_EQ(std::memcmp(&scene.sprites[i], &expected[i], sizeof(expected[i])), 0)
                    << i;
            }
        }

        return same;
    }

    std::vector<rf::core::SpriteInstance> hand_scene(
        const std::vector<rf::ecs::SpriteRenderer>& sprites,
        const std::vector<ecs::Entity>& entities)
    {
        std::vector<rf::core::SpriteInstance> expected;
        expected.reserve(sprites.size());

        for (std::size_t i = 0; i < sprites.size(); ++i)
        {
            expected.push_back(as_instance(sprites[i], entities[i]));
        }

        std::stable_sort(expected.begin(), expected.end(), identity_less);
        return expected;
    }
} // namespace

TEST(ExtractSprites, names_match_the_component_macros)
{
    EXPECT_STREQ(ecs::ComponentTraits<rf::ecs::SpriteRenderer>::name(), "SpriteRenderer");
    EXPECT_STREQ(ecs::ComponentTraits<rf::ecs::SceneBinding>::name(), "SceneBinding");
    EXPECT_STREQ(rf::ecs::ExtractSprites::ecs_name, "ExtractSprites");
}

TEST(ExtractSprites, empty_world_matches_empty_scene_hash)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    std::vector<rf::core::MaterialDesc> materials;
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 0, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);

    ASSERT_EQ(world.update(0.0f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_STREQ(world.last_error(), "");
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(command_hash_of(scene), empty_scene_hash());
    EXPECT_EQ(world.living_count(), 0u);
}

TEST(ExtractSprites, empty_query_writes_zero_sprites)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.register_component<ExtractTag>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const ecs::Entity tagged = world.create();
    ASSERT_FALSE(tagged.is_null());
    ASSERT_EQ(world.add<ExtractTag>(tagged, ExtractTag{4}), ecs::EStatus::Ok);

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 4, materials);
    scene.sprite_count = 7;
    storage[0].x = 42.0f;
    storage[0].entity_index = 77;
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);

    ASSERT_EQ(world.update(0.5f), ecs::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage[0].x), std::bit_cast<std::uint32_t>(42.0f));
    EXPECT_EQ(storage[0].entity_index, 77u);
    EXPECT_EQ(scene.material_count, 1u);
    EXPECT_EQ(command_hash_of(scene), empty_scene_hash());
    EXPECT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 0u);
}

TEST(ExtractSprites, one_entity_matches_hand_scene)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    rf::ecs::SpriteRenderer sprite = make_sprite(-0.0f, 3, 0);
    const ecs::Entity entity = add_sprite(world, sprite);
    EXPECT_EQ(entity.generation, 0u);

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 1, materials);
    scene.camera.clear_r = 0.1f;
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(0.25f), ecs::EStatus::Ok);

    const std::vector<rf::core::SpriteInstance> expected = hand_scene({sprite}, {entity});
    ASSERT_TRUE(expect_sprites(scene, expected));
    EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.sprites[0].x),
              std::bit_cast<std::uint32_t>(-0.0f));
    EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.camera.clear_r),
              std::bit_cast<std::uint32_t>(0.1f));

    rf::core::RenderScene hand{};
    std::vector<rf::core::SpriteInstance> hand_sprites = expected;
    hand.sprites = hand_sprites.data();
    hand.sprite_count = 1;
    hand.sprite_capacity = 1;
    hand.camera = scene.camera;
    hand.materials = materials.data();
    hand.material_count = 1;
    hand.material_capacity = 1;
    EXPECT_EQ(command_hash_of(scene), command_hash_of(hand));
    EXPECT_NE(command_hash_of(scene), empty_scene_hash());
}

TEST(ExtractSprites, many_entities_sort_by_identity)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.register_component<ExtractTag>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const ecs::Entity first = world.create();
    ASSERT_FALSE(first.is_null());
    ASSERT_EQ(world.add<ExtractTag>(first, ExtractTag{1}), ecs::EStatus::Ok);

    const rf::ecs::SpriteRenderer second_sprite = make_sprite(20.0f, 2, 1);
    const ecs::Entity second = add_sprite(world, second_sprite);
    const rf::ecs::SpriteRenderer first_sprite = make_sprite(10.0f, 1, 0);
    ASSERT_EQ(world.add<rf::ecs::SpriteRenderer>(first, first_sprite), ecs::EStatus::Ok);
    const rf::ecs::SpriteRenderer third_sprite = make_sprite(30.0f, 4, 0);
    const ecs::Entity third = add_sprite(world, third_sprite);

    std::vector<ecs::EntityIndex> visited;
    world.query<const rf::ecs::SpriteRenderer>().each(
        [&](ecs::Entity entity, const rf::ecs::SpriteRenderer&)
        {
            visited.push_back(entity.index);
        });
    ASSERT_EQ(visited.size(), 3u);
    EXPECT_EQ(visited[0], second.index);
    EXPECT_EQ(visited[1], third.index);
    EXPECT_EQ(visited[2], first.index);

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque),
                                                  material(rf::core::EBlendMode::Alpha)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 3, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(1.0f), ecs::EStatus::Ok);

    const std::vector<rf::core::SpriteInstance> expected =
        hand_scene({second_sprite, first_sprite, third_sprite}, {second, first, third});
    ASSERT_TRUE(expect_sprites(scene, expected));
    EXPECT_EQ(scene.sprites[0].entity_index, first.index);
    EXPECT_EQ(scene.sprites[1].entity_index, second.index);
    EXPECT_EQ(scene.sprites[2].entity_index, third.index);
    EXPECT_LT(scene.sprites[0].entity_index, scene.sprites[1].entity_index);
    EXPECT_LT(scene.sprites[1].entity_index, scene.sprites[2].entity_index);

    rf::core::RenderScene hand{};
    std::vector<rf::core::SpriteInstance> hand_sprites = expected;
    hand.sprites = hand_sprites.data();
    hand.sprite_count = static_cast<std::uint32_t>(hand_sprites.size());
    hand.sprite_capacity = hand.sprite_count;
    hand.camera = scene.camera;
    hand.materials = materials.data();
    hand.material_count = 2;
    hand.material_capacity = 2;
    EXPECT_EQ(command_hash_of(scene), command_hash_of(hand));
    EXPECT_NE(command_hash_of(scene), empty_scene_hash());
}

TEST(ExtractSprites, missing_singleton_leaves_scene_empty)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_FALSE(add_sprite(world, make_sprite(1.0f, 1, 0)).is_null());

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 2, materials);
    storage[0].x = 42.0f;

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_STREQ(world.last_error(), "");
    EXPECT_FALSE(world.has_singleton<rf::ecs::SceneBinding>());
    EXPECT_EQ(world.singleton<rf::ecs::SceneBinding>(), nullptr);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage[0].x), std::bit_cast<std::uint32_t>(42.0f));
}

TEST(ExtractSprites, null_scene_pointer_writes_nothing)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_FALSE(add_sprite(world, make_sprite(1.0f, 1, 0)).is_null());
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{}), ecs::EStatus::Ok);

    std::vector<rf::core::SpriteInstance> storage(1);
    rf::core::RenderScene scene{};
    scene.sprites = storage.data();
    scene.sprite_capacity = 1;
    scene.sprite_count = 5;
    storage[0].x = 42.0f;

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 5u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage[0].x), std::bit_cast<std::uint32_t>(42.0f));
}

TEST(ExtractSprites, extract_fills_the_scene_it_is_given)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const rf::ecs::SpriteRenderer sprite = make_sprite(6.0f, 2, 0);
    const ecs::Entity entity = add_sprite(world, sprite);
    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Premultiplied)};

    std::vector<rf::core::SpriteInstance> bound_storage;
    rf::core::RenderScene bound{};
    bind_storage(bound, bound_storage, 1, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&bound}), ecs::EStatus::Ok);

    std::vector<rf::core::SpriteInstance> direct_storage;
    rf::core::RenderScene direct{};
    bind_storage(direct, direct_storage, 1, materials);
    ASSERT_EQ(rf::ecs::extract(world, direct), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_sprites(direct, hand_scene({sprite}, {entity})));
    EXPECT_EQ(bound.sprite_count, 0u);

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    ASSERT_TRUE(expect_sprites(bound, hand_scene({sprite}, {entity})));
    EXPECT_EQ(command_hash_of(bound), command_hash_of(direct));
}

TEST(ExtractSprites, destroyed_entity_does_not_appear)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const rf::ecs::SpriteRenderer stale_sprite = make_sprite(1.0f, 1, 0);
    const rf::ecs::SpriteRenderer live_sprite = make_sprite(2.0f, 2, 0);
    const ecs::Entity stale = add_sprite(world, stale_sprite);
    const ecs::Entity live = add_sprite(world, live_sprite);
    ASSERT_EQ(world.destroy(stale), ecs::EStatus::Ok);
    EXPECT_FALSE(world.alive(stale));
    EXPECT_EQ(world.destroy(stale), ecs::EStatus::InvalidEntity);
    EXPECT_TRUE(world.alive(live));

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 2, materials);
    ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_sprites(scene, hand_scene({live_sprite}, {live})));
    EXPECT_NE(scene.sprites[0].entity_index, stale.index);
}

TEST(ExtractSprites, recycled_index_uses_new_generation)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const ecs::Entity stale = add_sprite(world, make_sprite(1.0f, 1, 0));
    ASSERT_EQ(world.destroy(stale), ecs::EStatus::Ok);
    const rf::ecs::SpriteRenderer recycled_sprite = make_sprite(9.0f, 4, 0);
    const ecs::Entity recycled = add_sprite(world, recycled_sprite);
    const rf::ecs::SpriteRenderer other_sprite = make_sprite(3.0f, 2, 0);
    const ecs::Entity other = add_sprite(world, other_sprite);

    EXPECT_EQ(recycled.index, stale.index);
    EXPECT_EQ(recycled.generation, stale.generation + 1u);
    EXPECT_LT(stale, recycled);
    EXPECT_FALSE(world.alive(stale));
    EXPECT_TRUE(world.alive(recycled));

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 2, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(0.125f), ecs::EStatus::Ok);

    const std::vector<rf::core::SpriteInstance> expected =
        hand_scene({recycled_sprite, other_sprite}, {recycled, other});
    ASSERT_TRUE(expect_sprites(scene, expected));
    EXPECT_EQ(scene.sprites[0].entity_index, recycled.index);
    EXPECT_EQ(scene.sprites[0].entity_generation, recycled.generation);
    EXPECT_EQ(scene.sprites[1].entity_index, other.index);
    EXPECT_EQ(scene.sprites[1].entity_generation, 0u);

    rf::core::RenderScene hand{};
    std::vector<rf::core::SpriteInstance> hand_sprites = expected;
    hand.sprites = hand_sprites.data();
    hand.sprite_count = static_cast<std::uint32_t>(hand_sprites.size());
    hand.sprite_capacity = hand.sprite_count;
    hand.camera = scene.camera;
    hand.materials = materials.data();
    hand.material_count = 1;
    hand.material_capacity = 1;
    EXPECT_EQ(command_hash_of(scene), command_hash_of(hand));
    EXPECT_NE(command_hash_of(scene), empty_scene_hash());
}

TEST(ExtractSprites, dependency_cycle_reports_the_path)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(world.register_system<Ea>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.register_system<Ez>(), ecs::EStatus::Ok);
    EXPECT_EQ(world.build(), ecs::EStatus::CycleDetected);
    EXPECT_STREQ(world.last_error(), "Ea -> Ez -> Ea");
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_EQ(world.update(0.016f), ecs::EStatus::CycleDetected);
    EXPECT_STREQ(world.last_error(), "Ea -> Ez -> Ea");
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
}

TEST(ExtractSprites, state_hash_matches_across_thread_counts)
{
    const auto run = [](std::uint32_t threads, rf::core::RenderScene& scene) -> std::uint64_t
    {
        ecs::World world = make_world(threads);
        EXPECT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
        EXPECT_EQ(world.build(), ecs::EStatus::Ok);
        EXPECT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);

        for (std::uint32_t i = 0; i < 4; ++i)
        {
            EXPECT_FALSE(
                add_sprite(world, make_sprite(static_cast<float>(i) + 0.5f, i, 0)).is_null());
        }

        EXPECT_EQ(world.update(0.25f), ecs::EStatus::Ok);
        EXPECT_EQ(scene.sprite_count, 4u);
        return world.state_hash();
    };

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 4, materials);

    const std::uint64_t one_thread = run(1, scene);
    const std::uint64_t one_hash = command_hash_of(scene);
    const std::uint64_t eight_threads = run(8, scene);
    const std::uint64_t eight_hash = command_hash_of(scene);
    EXPECT_EQ(one_thread, eight_threads);
    EXPECT_EQ(one_hash, eight_hash);
    EXPECT_NE(one_hash, one_thread);
    EXPECT_NE(one_hash, empty_scene_hash());
}

TEST(ExtractSprites, capacity_zero_full_and_overflow)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    rf::core::RenderScene empty{};
    empty.sprites = nullptr;
    empty.sprite_capacity = 0;
    empty.sprite_count = 9;
    ASSERT_EQ(rf::ecs::extract(world, empty), rf::core::EStatus::Ok);
    EXPECT_EQ(empty.sprite_count, 0u);

    ASSERT_FALSE(add_sprite(world, make_sprite(1.0f, 1, 0)).is_null());
    empty.sprite_count = 9;
    EXPECT_EQ(rf::ecs::extract(world, empty), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(empty.sprite_count, 9u);
    EXPECT_EQ(empty.sprites, nullptr);

    std::vector<rf::core::SpriteInstance> one(1);
    rf::core::RenderScene full{};
    full.sprites = one.data();
    full.sprite_capacity = 1;
    full.sprite_count = 9;
    one[0].x = 42.0f;
    ASSERT_EQ(rf::ecs::extract(world, full), rf::core::EStatus::Ok);
    EXPECT_EQ(full.sprite_count, 1u);
    EXPECT_EQ(full.sprites[0].entity_generation, 0u);

    ASSERT_FALSE(add_sprite(world, make_sprite(2.0f, 2, 0)).is_null());
    ASSERT_FALSE(add_sprite(world, make_sprite(3.0f, 3, 0)).is_null());
    std::vector<rf::core::SpriteInstance> three(3);
    rf::core::RenderScene exact{};
    exact.sprites = three.data();
    exact.sprite_capacity = 3;
    exact.sprite_count = 1;
    ASSERT_EQ(rf::ecs::extract(world, exact), rf::core::EStatus::Ok);
    EXPECT_EQ(exact.sprite_count, 3u);

    std::vector<rf::core::SpriteInstance> two(2);
    rf::core::RenderScene overflow{};
    overflow.sprites = two.data();
    overflow.sprite_capacity = 2;
    overflow.sprite_count = 11;
    two[0].x = 42.0f;
    two[0].entity_index = 77;
    EXPECT_EQ(rf::ecs::extract(world, overflow), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(overflow.sprite_count, 11u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(two[0].x), std::bit_cast<std::uint32_t>(42.0f));
    EXPECT_EQ(two[0].entity_index, 77u);

    rf::core::RenderScene missing{};
    missing.sprites = nullptr;
    missing.sprite_capacity = 4;
    missing.sprite_count = 11;
    EXPECT_EQ(rf::ecs::extract(world, missing), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(missing.sprite_count, 11u);
    EXPECT_EQ(missing.sprites, nullptr);
}

TEST(ExtractSprites, late_sees_update_phase_write)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, true), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const rf::ecs::SpriteRenderer sprite = make_sprite(1.0f, 1, 0);
    const ecs::Entity entity = add_sprite(world, sprite);
    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    std::vector<rf::core::SpriteInstance> storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 1, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(0.5f), ecs::EStatus::Ok);

    rf::ecs::SpriteRenderer stamped = sprite;
    stamped.x = 8.0f;
    ASSERT_TRUE(expect_sprites(scene, hand_scene({stamped}, {entity})));
}

TEST(ExtractSprites, copies_non_finite_bits)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    rf::ecs::SpriteRenderer sprite = make_sprite(1.0f, 1, 0);
    sprite.y = std::numeric_limits<float>::quiet_NaN();
    const ecs::Entity entity = add_sprite(world, sprite);
    std::vector<rf::core::SpriteInstance> storage(1);
    rf::core::RenderScene scene{};
    scene.sprites = storage.data();
    scene.sprite_capacity = 1;
    ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_sprites(scene, hand_scene({sprite}, {entity})));

    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    scene.camera = empty_camera();
    scene.materials = materials.data();
    scene.material_count = 1;
    scene.material_capacity = 1;
    rf::core::CommandStream stream{};
    rf::core::DrawSpritesCommand draw{};
    rf::core::GpuSpriteInstance instance{};
    stream.draws = &draw;
    stream.draw_capacity = 1;
    stream.instances = &instance;
    stream.instance_capacity = 1;
    EXPECT_EQ(rf::core::build_commands(scene, rf::core::BuildDesc{1}, stream),
              rf::core::EStatus::InvalidArgument);
}
