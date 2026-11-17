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

namespace rf::ecs
{
    void set_extract_workers_for_test(std::uint32_t workers);
}

struct ExtractTag
{
    std::uint32_t value;
};
ECS_COMPONENT(ExtractTag);

template <std::uint32_t Id>
struct BoundaryTag
{
    std::uint32_t value;
};

static_assert(std::is_trivially_copyable_v<BoundaryTag<1>>);
static_assert(std::is_trivially_destructible_v<BoundaryTag<1>>);

namespace ecs
{
    template <std::uint32_t Id>
    struct ComponentTraits<BoundaryTag<Id>>
    {
        static constexpr const char* name()
        {
            static_assert(Id >= 1u && Id <= 7u);
            constexpr const char* labels[] = {
                "BoundaryTag1",
                "BoundaryTag2",
                "BoundaryTag3",
                "BoundaryTag4",
                "BoundaryTag5",
                "BoundaryTag6",
                "BoundaryTag7",
            };
            return labels[Id - 1u];
        }

        static constexpr EComponentFlags flags()
        {
            return EComponentFlags::None;
        }
    };
} // namespace ecs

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

    struct Columns
    {
        std::vector<rf::core::SpritePosition> positions;
        std::vector<rf::core::SpriteSize> sizes;
        std::vector<rf::core::SpriteRotation> rotations;
        std::vector<rf::core::SpriteUv> uvs;
        std::vector<rf::core::SpriteColor> colors;
        std::vector<rf::core::SpriteBatchKey> keys;

        void bind(rf::core::RenderScene& scene,
                  std::uint32_t capacity,
                  std::vector<rf::core::MaterialDesc>& materials)
        {
            positions.assign(capacity, {});
            sizes.assign(capacity, {});
            rotations.assign(capacity, {});
            uvs.assign(capacity, {});
            colors.assign(capacity, {});
            keys.assign(capacity, {});
            scene.positions = capacity == 0 ? nullptr : positions.data();
            scene.sizes = capacity == 0 ? nullptr : sizes.data();
            scene.rotations = capacity == 0 ? nullptr : rotations.data();
            scene.uvs = capacity == 0 ? nullptr : uvs.data();
            scene.colors = capacity == 0 ? nullptr : colors.data();
            scene.batch_keys = capacity == 0 ? nullptr : keys.data();
            scene.sprite_capacity = capacity;
            scene.sprite_count = 0;
            scene.camera = empty_camera();
            scene.materials = materials.empty() ? nullptr : materials.data();
            scene.material_count = static_cast<std::uint32_t>(materials.size());
            scene.material_capacity = scene.material_count;
        }
    };

    void bind_storage(rf::core::RenderScene& scene,
                      Columns& columns,
                      std::uint32_t capacity,
                      std::vector<rf::core::MaterialDesc>& materials)
    {
        columns.bind(scene, capacity, materials);
    }

    void attach_filled(rf::core::RenderScene& scene,
                       Columns& columns,
                       const std::vector<rf::core::SpriteInstance>& sprites,
                       std::vector<rf::core::MaterialDesc>& materials,
                       const rf::core::Camera& camera)
    {
        columns.bind(scene, static_cast<std::uint32_t>(sprites.size()), materials);

        if (!sprites.empty())
        {
            EXPECT_EQ(rf::core::fill_sprites(scene,
                                             sprites.data(),
                                             static_cast<std::uint32_t>(sprites.size())),
                      rf::core::EStatus::Ok);
        }

        scene.camera = camera;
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
        Columns hand_columns;
        rf::core::RenderScene hand{};
        std::vector<rf::core::MaterialDesc> materials;
        hand_columns.bind(hand, static_cast<std::uint32_t>(expected.size()), materials);

        if (!expected.empty())
        {
            if (rf::core::fill_sprites(hand,
                                       expected.data(),
                                       static_cast<std::uint32_t>(expected.size())) !=
                rf::core::EStatus::Ok)
            {
                return false;
            }
        }

        const auto count = static_cast<std::uint32_t>(expected.size());
        const auto mismatch = [&](const void* left, const void* right, std::size_t bytes)
        {
            if (count == 0)
            {
                return false;
            }

            return std::memcmp(left, right, bytes) != 0;
        };

        if (mismatch(scene.positions, hand.positions, count * sizeof(rf::core::SpritePosition)) ||
            mismatch(scene.sizes, hand.sizes, count * sizeof(rf::core::SpriteSize)) ||
            mismatch(scene.rotations, hand.rotations, count * sizeof(rf::core::SpriteRotation)) ||
            mismatch(scene.uvs, hand.uvs, count * sizeof(rf::core::SpriteUv)) ||
            mismatch(scene.colors, hand.colors, count * sizeof(rf::core::SpriteColor)) ||
            mismatch(scene.batch_keys, hand.batch_keys, count * sizeof(rf::core::SpriteBatchKey)))
        {
            same = false;
            EXPECT_TRUE(false);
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

    struct ExtractWorkerGuard
    {
        ~ExtractWorkerGuard()
        {
            rf::ecs::set_extract_workers_for_test(0);
        }
    };

    rf::ecs::SpriteRenderer varied_sprite(std::uint32_t index)
    {
        rf::ecs::SpriteRenderer sprite =
            make_sprite(static_cast<float>(index), index % 8u, index % 3u);
        const std::uint32_t kind = index % 5u;

        if (kind == 0u)
        {
            sprite.rotation = 0.0f;
        }
        else if (kind == 1u)
        {
            sprite.rotation = -0.0f;
        }
        else if (kind == 2u)
        {
            sprite.rotation = 0.15f * static_cast<float>(index + 1u);
        }
        else if (kind == 3u)
        {
            sprite.rotation = std::numeric_limits<float>::infinity();
        }
        else
        {
            sprite.rotation = std::numeric_limits<float>::quiet_NaN();
        }

        return sprite;
    }

    std::vector<std::uint32_t> sprite_run_lengths(ecs::World& world)
    {
        std::vector<std::uint32_t> lengths;
        const rf::ecs::SpriteRenderer* base = nullptr;
        std::uint32_t length = 0;
        world.query<const rf::ecs::SpriteRenderer>().each(
            [&](ecs::Entity, const rf::ecs::SpriteRenderer& sprite)
            {
                const rf::ecs::SpriteRenderer* pointer = &sprite;

                if (length == 0u || pointer != base + length)
                {
                    if (length != 0u)
                    {
                        lengths.push_back(length);
                    }

                    base = pointer;
                    length = 1u;
                }
                else
                {
                    ++length;
                }
            });

        if (length != 0u)
        {
            lengths.push_back(length);
        }

        return lengths;
    }

    void expect_same_columns(const Columns& left, const Columns& right, std::uint32_t count)
    {
        if (count == 0u)
        {
            return;
        }

        EXPECT_EQ(std::memcmp(left.positions.data(),
                              right.positions.data(),
                              count * sizeof(rf::core::SpritePosition)),
                  0);
        EXPECT_EQ(std::memcmp(left.sizes.data(),
                              right.sizes.data(),
                              count * sizeof(rf::core::SpriteSize)),
                  0);
        EXPECT_EQ(std::memcmp(left.rotations.data(),
                              right.rotations.data(),
                              count * sizeof(rf::core::SpriteRotation)),
                  0);
        EXPECT_EQ(
            std::memcmp(left.uvs.data(), right.uvs.data(), count * sizeof(rf::core::SpriteUv)),
            0);
        EXPECT_EQ(std::memcmp(left.colors.data(),
                              right.colors.data(),
                              count * sizeof(rf::core::SpriteColor)),
                  0);
        EXPECT_EQ(std::memcmp(left.keys.data(),
                              right.keys.data(),
                              count * sizeof(rf::core::SpriteBatchKey)),
                  0);
    }

    ecs::World make_small_chunk_world()
    {
        ecs::WorldConfig config{};
        config.thread_count = 1;
        config.chunk_bytes = 1024;
        return ecs::World(config);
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
    Columns storage;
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
    Columns storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 4, materials);
    scene.sprite_count = 7;
    storage.positions[0].x = 42.0f;
    storage.keys[0].entity_index = 77;
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);

    ASSERT_EQ(world.update(0.5f), ecs::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage.positions[0].x),
              std::bit_cast<std::uint32_t>(42.0f));
    EXPECT_EQ(storage.keys[0].entity_index, 77u);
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
    Columns storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 1, materials);
    scene.camera.clear_r = 0.1f;
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(0.25f), ecs::EStatus::Ok);

    const std::vector<rf::core::SpriteInstance> expected = hand_scene({sprite}, {entity});
    ASSERT_TRUE(expect_sprites(scene, expected));
    EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.positions[0].x),
              std::bit_cast<std::uint32_t>(-0.0f));
    EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.camera.clear_r),
              std::bit_cast<std::uint32_t>(0.1f));

    rf::core::RenderScene hand{};
    Columns hand_columns;
    attach_filled(hand, hand_columns, expected, materials, scene.camera);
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
    Columns storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 3, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(1.0f), ecs::EStatus::Ok);

    const std::vector<rf::core::SpriteInstance> expected =
        hand_scene({second_sprite, first_sprite, third_sprite}, {second, first, third});
    ASSERT_TRUE(expect_sprites(scene, expected));
    EXPECT_EQ(scene.batch_keys[0].entity_index, first.index);
    EXPECT_EQ(scene.batch_keys[1].entity_index, second.index);
    EXPECT_EQ(scene.batch_keys[2].entity_index, third.index);
    EXPECT_LT(scene.batch_keys[0].entity_index, scene.batch_keys[1].entity_index);
    EXPECT_LT(scene.batch_keys[1].entity_index, scene.batch_keys[2].entity_index);

    rf::core::RenderScene hand{};
    Columns hand_columns;
    attach_filled(hand, hand_columns, expected, materials, scene.camera);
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
    Columns storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 2, materials);
    storage.positions[0].x = 42.0f;

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_STREQ(world.last_error(), "");
    EXPECT_FALSE(world.has_singleton<rf::ecs::SceneBinding>());
    EXPECT_EQ(world.singleton<rf::ecs::SceneBinding>(), nullptr);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage.positions[0].x),
              std::bit_cast<std::uint32_t>(42.0f));
}

TEST(ExtractSprites, null_scene_pointer_writes_nothing)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_FALSE(add_sprite(world, make_sprite(1.0f, 1, 0)).is_null());
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{}), ecs::EStatus::Ok);

    Columns storage;
    rf::core::RenderScene scene{};
    std::vector<rf::core::MaterialDesc> none;
    storage.bind(scene, 1, none);
    scene.sprite_count = 5;
    storage.positions[0].x = 42.0f;

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 5u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage.positions[0].x),
              std::bit_cast<std::uint32_t>(42.0f));
}

TEST(ExtractSprites, extract_fills_the_scene_it_is_given)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const rf::ecs::SpriteRenderer sprite = make_sprite(6.0f, 2, 0);
    const ecs::Entity entity = add_sprite(world, sprite);
    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Premultiplied)};

    Columns bound_storage;
    rf::core::RenderScene bound{};
    bind_storage(bound, bound_storage, 1, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&bound}), ecs::EStatus::Ok);

    Columns direct_storage;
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
    Columns storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 2, materials);
    ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_sprites(scene, hand_scene({live_sprite}, {live})));
    EXPECT_NE(scene.batch_keys[0].entity_index, stale.index);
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
    Columns storage;
    rf::core::RenderScene scene{};
    bind_storage(scene, storage, 2, materials);
    ASSERT_EQ(world.set_singleton(rf::ecs::SceneBinding{&scene}), ecs::EStatus::Ok);
    ASSERT_EQ(world.update(0.125f), ecs::EStatus::Ok);

    const std::vector<rf::core::SpriteInstance> expected =
        hand_scene({recycled_sprite, other_sprite}, {recycled, other});
    ASSERT_TRUE(expect_sprites(scene, expected));
    EXPECT_EQ(scene.batch_keys[0].entity_index, recycled.index);
    EXPECT_EQ(scene.batch_keys[0].entity_generation, recycled.generation);
    EXPECT_EQ(scene.batch_keys[1].entity_index, other.index);
    EXPECT_EQ(scene.batch_keys[1].entity_generation, 0u);

    rf::core::RenderScene hand{};
    Columns hand_columns;
    attach_filled(hand, hand_columns, expected, materials, scene.camera);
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
    Columns storage;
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
    empty.positions = nullptr;
    empty.sprite_capacity = 0;
    empty.sprite_count = 9;
    ASSERT_EQ(rf::ecs::extract(world, empty), rf::core::EStatus::Ok);
    EXPECT_EQ(empty.sprite_count, 0u);

    ASSERT_FALSE(add_sprite(world, make_sprite(1.0f, 1, 0)).is_null());
    empty.sprite_count = 9;
    EXPECT_EQ(rf::ecs::extract(world, empty), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(empty.sprite_count, 9u);
    EXPECT_EQ(empty.positions, nullptr);

    Columns one;
    rf::core::RenderScene full{};
    std::vector<rf::core::MaterialDesc> none;
    one.bind(full, 1, none);
    full.sprite_count = 9;
    one.positions[0].x = 42.0f;
    ASSERT_EQ(rf::ecs::extract(world, full), rf::core::EStatus::Ok);
    EXPECT_EQ(full.sprite_count, 1u);
    EXPECT_EQ(full.batch_keys[0].entity_generation, 0u);

    ASSERT_FALSE(add_sprite(world, make_sprite(2.0f, 2, 0)).is_null());
    ASSERT_FALSE(add_sprite(world, make_sprite(3.0f, 3, 0)).is_null());
    Columns three;
    rf::core::RenderScene exact{};
    three.bind(exact, 3, none);
    exact.sprite_count = 1;
    ASSERT_EQ(rf::ecs::extract(world, exact), rf::core::EStatus::Ok);
    EXPECT_EQ(exact.sprite_count, 3u);

    Columns two;
    rf::core::RenderScene overflow{};
    two.bind(overflow, 2, none);
    overflow.sprite_count = 11;
    two.positions[0].x = 42.0f;
    two.keys[0].entity_index = 77;
    EXPECT_EQ(rf::ecs::extract(world, overflow), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(overflow.sprite_count, 11u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(two.positions[0].x),
              std::bit_cast<std::uint32_t>(42.0f));
    EXPECT_EQ(two.keys[0].entity_index, 77u);

    rf::core::RenderScene missing{};
    missing.positions = nullptr;
    missing.sprite_capacity = 4;
    missing.sprite_count = 11;
    EXPECT_EQ(rf::ecs::extract(world, missing), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(missing.sprite_count, 11u);
    EXPECT_EQ(missing.positions, nullptr);
}

TEST(ExtractSprites, late_sees_update_phase_write)
{
    ecs::World world = make_world(1);
    ASSERT_EQ(register_extraction(world, true), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    const rf::ecs::SpriteRenderer sprite = make_sprite(1.0f, 1, 0);
    const ecs::Entity entity = add_sprite(world, sprite);
    std::vector<rf::core::MaterialDesc> materials{material(rf::core::EBlendMode::Opaque)};
    Columns storage;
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
    Columns storage;
    rf::core::RenderScene scene{};
    std::vector<rf::core::MaterialDesc> none;
    storage.bind(scene, 1, none);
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

TEST(ExtractSprites, parallel_fill_matches_across_worker_counts)
{
    ExtractWorkerGuard guard;
    ecs::World world = make_small_chunk_world();
    ASSERT_EQ(world.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    constexpr std::uint32_t sprite_count = 40;
    std::vector<rf::ecs::SpriteRenderer> sprites;
    std::vector<ecs::Entity> entities;
    sprites.reserve(sprite_count);
    entities.reserve(sprite_count);

    for (std::uint32_t index = 0; index < sprite_count; ++index)
    {
        sprites.push_back(varied_sprite(index));
        entities.push_back(add_sprite(world, sprites.back()));
    }

    const std::vector<std::uint32_t> runs = sprite_run_lengths(world);
    ASSERT_GE(runs.size(), 2u);
    EXPECT_LT(runs.back(), runs.front());

    const std::vector<rf::core::SpriteInstance> expected = hand_scene(sprites, entities);
    std::vector<rf::core::MaterialDesc> materials;
    Columns storage;
    rf::core::RenderScene scene{};
    storage.bind(scene, sprite_count + 1u, materials);
    storage.positions[sprite_count].x = 42.0f;
    storage.rotations[sprite_count].angle = 7.0f;

    Columns first;
    const std::uint32_t workers[] = {1u, 2u, 3u, 8u};

    for (std::uint32_t count : workers)
    {
        rf::ecs::set_extract_workers_for_test(count);
        ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
        ASSERT_TRUE(expect_sprites(scene, expected));

        if (count == 1u)
        {
            first = storage;
        }
        else
        {
            expect_same_columns(storage, first, sprite_count);
        }
    }

    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage.positions[sprite_count].x),
              std::bit_cast<std::uint32_t>(42.0f));
    EXPECT_EQ(std::bit_cast<std::uint32_t>(storage.rotations[sprite_count].angle),
              std::bit_cast<std::uint32_t>(7.0f));

    bool saw_zero = false;
    bool saw_negative_zero = false;

    for (std::uint32_t index = 0; index < sprite_count; ++index)
    {
        const std::uint32_t angle = std::bit_cast<std::uint32_t>(scene.rotations[index].angle);

        if (angle == std::bit_cast<std::uint32_t>(0.0f) ||
            angle == std::bit_cast<std::uint32_t>(-0.0f))
        {
            EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.rotations[index].cos_angle),
                      std::bit_cast<std::uint32_t>(1.0f));
            EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.rotations[index].sin_angle),
                      std::bit_cast<std::uint32_t>(0.0f));
        }

        if (angle == std::bit_cast<std::uint32_t>(0.0f))
        {
            saw_zero = true;
        }

        if (angle == std::bit_cast<std::uint32_t>(-0.0f))
        {
            saw_negative_zero = true;
        }
    }

    EXPECT_TRUE(saw_zero);
    EXPECT_TRUE(saw_negative_zero);
}

TEST(ExtractSprites, unordered_parallel_fill_sorts_rotation_pair)
{
    ExtractWorkerGuard guard;
    ecs::World world = make_small_chunk_world();
    ASSERT_EQ(world.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    constexpr std::uint32_t sprite_count = 40;
    std::vector<ecs::Entity> created;
    created.reserve(sprite_count);

    for (std::uint32_t index = 0; index < sprite_count; ++index)
    {
        created.push_back(add_sprite(world, varied_sprite(index)));
    }

    ASSERT_EQ(world.destroy(created[0]), ecs::EStatus::Ok);
    ASSERT_EQ(world.destroy(created[5]), ecs::EStatus::Ok);
    ASSERT_EQ(world.destroy(created[10]), ecs::EStatus::Ok);
    ASSERT_EQ(world.destroy(created[20]), ecs::EStatus::Ok);

    std::vector<rf::ecs::SpriteRenderer> sprites;
    std::vector<ecs::Entity> entities;
    world.query<const rf::ecs::SpriteRenderer>().each(
        [&](ecs::Entity entity, const rf::ecs::SpriteRenderer& sprite)
        {
            entities.push_back(entity);
            sprites.push_back(sprite);
        });
    ASSERT_EQ(sprites.size(), sprite_count - 4u);

    bool scrambled = false;

    for (std::size_t index = 1; index < entities.size(); ++index)
    {
        if (entities[index].index < entities[index - 1].index)
        {
            scrambled = true;
        }
    }

    ASSERT_TRUE(scrambled);
    ASSERT_GE(sprite_run_lengths(world).size(), 2u);

    const std::vector<rf::core::SpriteInstance> expected = hand_scene(sprites, entities);
    std::vector<rf::core::MaterialDesc> materials;
    Columns storage;
    rf::core::RenderScene scene{};
    storage.bind(scene, static_cast<std::uint32_t>(sprites.size()), materials);
    Columns first;
    const std::uint32_t workers[] = {1u, 2u, 3u, 8u};

    for (std::uint32_t count : workers)
    {
        rf::ecs::set_extract_workers_for_test(count);
        ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
        ASSERT_TRUE(expect_sprites(scene, expected));

        for (std::uint32_t index = 1; index < scene.sprite_count; ++index)
        {
            EXPECT_FALSE(
                scene.batch_keys[index].entity_index < scene.batch_keys[index - 1].entity_index ||
                (scene.batch_keys[index].entity_index == scene.batch_keys[index - 1].entity_index &&
                 scene.batch_keys[index].entity_generation <
                     scene.batch_keys[index - 1].entity_generation));
        }

        if (count == 1u)
        {
            first = storage;
        }
        else
        {
            expect_same_columns(storage, first, scene.sprite_count);
        }
    }
}

TEST(ExtractSprites, empty_and_single_sprite_ignore_worker_count)
{
    ExtractWorkerGuard guard;
    const std::uint32_t workers[] = {1u, 2u, 3u, 8u};

    for (std::uint32_t count : workers)
    {
        rf::ecs::set_extract_workers_for_test(count);
        ecs::World empty = make_world(1);
        ASSERT_EQ(empty.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
        ASSERT_EQ(empty.build(), ecs::EStatus::Ok);

        std::vector<rf::core::MaterialDesc> materials;
        Columns empty_storage;
        rf::core::RenderScene empty_scene{};
        empty_storage.bind(empty_scene, 4, materials);
        empty_scene.sprite_count = 3;
        empty_storage.positions[0].x = 42.0f;
        empty_storage.keys[0].entity_index = 77;
        ASSERT_EQ(rf::ecs::extract(empty, empty_scene), rf::core::EStatus::Ok);
        EXPECT_EQ(empty_scene.sprite_count, 0u);
        EXPECT_EQ(std::bit_cast<std::uint32_t>(empty_storage.positions[0].x),
                  std::bit_cast<std::uint32_t>(42.0f));
        EXPECT_EQ(empty_storage.keys[0].entity_index, 77u);

        ecs::World single = make_world(1);
        ASSERT_EQ(single.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
        ASSERT_EQ(single.build(), ecs::EStatus::Ok);
        rf::ecs::SpriteRenderer sprite = make_sprite(4.0f, 2, 0);
        sprite.rotation = 0.0f;
        const ecs::Entity entity = add_sprite(single, sprite);
        Columns single_storage;
        rf::core::RenderScene single_scene{};
        single_storage.bind(single_scene, 1, materials);
        ASSERT_EQ(rf::ecs::extract(single, single_scene), rf::core::EStatus::Ok);
        ASSERT_TRUE(expect_sprites(single_scene, hand_scene({sprite}, {entity})));
        EXPECT_EQ(std::bit_cast<std::uint32_t>(single_scene.rotations[0].angle),
                  std::bit_cast<std::uint32_t>(0.0f));
        EXPECT_EQ(std::bit_cast<std::uint32_t>(single_scene.rotations[0].cos_angle),
                  std::bit_cast<std::uint32_t>(1.0f));
        EXPECT_EQ(std::bit_cast<std::uint32_t>(single_scene.rotations[0].sin_angle),
                  std::bit_cast<std::uint32_t>(0.0f));
    }
}

namespace
{
    bool entity_before(ecs::Entity left, ecs::Entity right)
    {
        if (left.index != right.index)
        {
            return left.index < right.index;
        }

        return left.generation < right.generation;
    }

    bool entities_ordered(const std::vector<ecs::Entity>& entities,
                          std::uint32_t begin,
                          std::uint32_t end)
    {
        for (std::uint32_t index = begin + 1u; index < end; ++index)
        {
            if (entity_before(entities[index], entities[index - 1u]))
            {
                return false;
            }
        }

        return true;
    }

    std::uint32_t worker_run_begin(std::uint32_t index, std::uint32_t count, std::uint32_t ranges)
    {
        const std::uint32_t base = count / ranges;
        const std::uint32_t extra = count % ranges;

        if (index < extra)
        {
            return index * (base + 1u);
        }

        return extra * (base + 1u) + (index - extra) * base;
    }

    template <std::uint32_t Id>
    bool add_tag_if(ecs::World& world, ecs::Entity entity, std::uint32_t id, ecs::EStatus& status)
    {
        if (id != Id)
        {
            return false;
        }

        status = world.add(entity, BoundaryTag<Id>{id});
        return true;
    }

    void add_boundary_tag(ecs::World& world, ecs::Entity entity, std::uint32_t id)
    {
        ecs::EStatus status = ecs::EStatus::InvalidEntity;
        const bool matched =
            add_tag_if<1>(world, entity, id, status) || add_tag_if<2>(world, entity, id, status) ||
            add_tag_if<3>(world, entity, id, status) || add_tag_if<4>(world, entity, id, status) ||
            add_tag_if<5>(world, entity, id, status) || add_tag_if<6>(world, entity, id, status) ||
            add_tag_if<7>(world, entity, id, status);
        EXPECT_TRUE(matched);
        EXPECT_EQ(status, ecs::EStatus::Ok);
    }

    template <std::uint32_t Id>
    bool register_tag_if(ecs::World& world, std::uint32_t id, ecs::EStatus& status)
    {
        if (id != Id)
        {
            return false;
        }

        status = world.register_component<BoundaryTag<Id>>();
        return true;
    }

    void register_boundary_tag(ecs::World& world, std::uint32_t id)
    {
        ecs::EStatus status = ecs::EStatus::InvalidEntity;
        const bool matched =
            register_tag_if<1>(world, id, status) || register_tag_if<2>(world, id, status) ||
            register_tag_if<3>(world, id, status) || register_tag_if<4>(world, id, status) ||
            register_tag_if<5>(world, id, status) || register_tag_if<6>(world, id, status) ||
            register_tag_if<7>(world, id, status);
        EXPECT_TRUE(matched);
        EXPECT_EQ(status, ecs::EStatus::Ok);
    }

    ecs::World make_single_run_unsorted()
    {
        ecs::World world = make_world(1);
        EXPECT_EQ(world.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
        EXPECT_EQ(world.build(), ecs::EStatus::Ok);
        const ecs::Entity first = add_sprite(world, varied_sprite(1));
        EXPECT_EQ(add_sprite(world, varied_sprite(2)).is_null(), false);
        EXPECT_EQ(world.destroy(first), ecs::EStatus::Ok);
        EXPECT_EQ(add_sprite(world, varied_sprite(3)).is_null(), false);
        return world;
    }

    ecs::World make_boundary_world(std::uint32_t workers)
    {
        ecs::World world = make_world(1);
        EXPECT_EQ(world.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);

        for (std::uint32_t id = 1u; id < workers; ++id)
        {
            register_boundary_tag(world, id);
        }

        EXPECT_EQ(world.build(), ecs::EStatus::Ok);

        std::vector<std::vector<ecs::Entity>> groups(workers);
        constexpr std::uint32_t per_group = 2u;

        for (std::uint32_t slot = 0u; slot < per_group; ++slot)
        {
            const ecs::Entity entity = world.create();
            EXPECT_FALSE(entity.is_null());
            add_boundary_tag(world, entity, workers - 1u);
            groups[workers - 1u].push_back(entity);
        }

        for (std::uint32_t slot = 0u; slot < per_group; ++slot)
        {
            const ecs::Entity entity = world.create();
            EXPECT_FALSE(entity.is_null());
            groups[0].push_back(entity);
        }

        for (std::uint32_t group = 1u; group + 1u < workers; ++group)
        {
            for (std::uint32_t slot = 0u; slot < per_group; ++slot)
            {
                const ecs::Entity entity = world.create();
                EXPECT_FALSE(entity.is_null());
                add_boundary_tag(world, entity, group);
                groups[group].push_back(entity);
            }
        }

        std::uint32_t sprite_index = 0u;

        for (std::uint32_t group = 0u; group < workers; ++group)
        {
            for (ecs::Entity entity : groups[group])
            {
                EXPECT_EQ(world.add(entity, varied_sprite(sprite_index)), ecs::EStatus::Ok);
                ++sprite_index;
            }
        }

        return world;
    }

    void expect_boundary_fixture(ecs::World& world, std::uint32_t workers)
    {
        std::vector<ecs::Entity> entities;
        world.query<const rf::ecs::SpriteRenderer>().each(
            [&](ecs::Entity entity, const rf::ecs::SpriteRenderer&)
            {
                entities.push_back(entity);
            });
        const std::vector<std::uint32_t> runs = sprite_run_lengths(world);

        if (workers == 1u)
        {
            ASSERT_EQ(runs.size(), 1u);
            ASSERT_FALSE(
                entities_ordered(entities, 0u, static_cast<std::uint32_t>(entities.size())));
            return;
        }

        ASSERT_EQ(runs.size(), workers);
        std::vector<std::uint32_t> offsets(runs.size() + 1u, 0u);

        for (std::uint32_t index = 0u; index < runs.size(); ++index)
        {
            offsets[index + 1u] = offsets[index] + runs[index];
        }

        ASSERT_EQ(offsets.back(), entities.size());
        const auto run_count = static_cast<std::uint32_t>(runs.size());
        bool boundary_break = false;

        for (std::uint32_t worker = 0u; worker < workers; ++worker)
        {
            const std::uint32_t run_begin = worker_run_begin(worker, run_count, workers);
            const std::uint32_t run_end = worker_run_begin(worker + 1u, run_count, workers);
            const std::uint32_t begin = offsets[run_begin];
            const std::uint32_t end = offsets[run_end];
            EXPECT_TRUE(entities_ordered(entities, begin, end));

            if (worker > 0u)
            {
                if (entity_before(entities[begin], entities[begin - 1u]))
                {
                    boundary_break = true;
                }
            }
        }

        EXPECT_TRUE(boundary_break);
    }

    void expect_extract_orders_fixture(ecs::World& world)
    {
        std::vector<rf::ecs::SpriteRenderer> sprites;
        std::vector<ecs::Entity> entities;
        world.query<const rf::ecs::SpriteRenderer>().each(
            [&](ecs::Entity entity, const rf::ecs::SpriteRenderer& sprite)
            {
                entities.push_back(entity);
                sprites.push_back(sprite);
            });
        const std::vector<rf::core::SpriteInstance> expected = hand_scene(sprites, entities);
        std::vector<rf::core::MaterialDesc> materials;
        Columns storage;
        rf::core::RenderScene scene{};
        storage.bind(scene, static_cast<std::uint32_t>(sprites.size()), materials);
        ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
        ASSERT_TRUE(expect_sprites(scene, expected));

        for (std::uint32_t index = 1u; index < scene.sprite_count; ++index)
        {
            const bool inverted =
                scene.batch_keys[index].entity_index < scene.batch_keys[index - 1u].entity_index ||
                (scene.batch_keys[index].entity_index ==
                     scene.batch_keys[index - 1u].entity_index &&
                 scene.batch_keys[index].entity_generation <
                     scene.batch_keys[index - 1u].entity_generation);
            EXPECT_FALSE(inverted);
        }
    }
} // namespace

TEST(ExtractSprites, disabled_rows_are_omitted_and_ordered)
{
    ExtractWorkerGuard guard;
    ecs::World world = make_world(1);
    ASSERT_EQ(world.register_component<rf::ecs::SpriteRenderer>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);

    constexpr std::uint32_t sprite_count = 16;
    std::vector<rf::ecs::SpriteRenderer> sprites;
    std::vector<ecs::Entity> entities;
    sprites.reserve(sprite_count);
    entities.reserve(sprite_count);

    for (std::uint32_t index = 0; index < sprite_count; ++index)
    {
        sprites.push_back(varied_sprite(index));
        entities.push_back(add_sprite(world, sprites.back()));
    }

    std::uint32_t chunks = 0;
    std::uint32_t rows = 0;
    world.query<const rf::ecs::SpriteRenderer>().each_chunk(
        [&](std::uint32_t count,
            const ecs::Entity*,
            ecs::ColumnSpan<const rf::ecs::SpriteRenderer> column)
        {
            ++chunks;
            rows += count;
            EXPECT_EQ(column.stride(), sizeof(rf::ecs::SpriteRenderer));
        });
    ASSERT_EQ(chunks, 1u);
    ASSERT_EQ(rows, sprite_count);

    std::vector<rf::ecs::SpriteRenderer> kept_sprites;
    std::vector<ecs::Entity> kept;
    kept_sprites.reserve(sprite_count / 2u);
    kept.reserve(sprite_count / 2u);

    for (std::uint32_t index = 0; index < sprite_count; ++index)
    {
        if ((index % 2u) == 1u)
        {
            ASSERT_EQ(world.set_enabled(entities[index], false), ecs::EStatus::Ok);
            EXPECT_TRUE(world.alive(entities[index]));
            EXPECT_FALSE(world.is_enabled(entities[index]));
        }
        else
        {
            EXPECT_TRUE(world.is_enabled(entities[index]));
            kept_sprites.push_back(sprites[index]);
            kept.push_back(entities[index]);
        }
    }

    ASSERT_EQ(world.living_count(), sprite_count);
    ASSERT_EQ(world.query<const rf::ecs::SpriteRenderer>().count(), kept.size());

    chunks = 0;
    rows = 0;
    world.query<const rf::ecs::SpriteRenderer>().each_chunk(
        [&](std::uint32_t count,
            const ecs::Entity* run_entities,
            ecs::ColumnSpan<const rf::ecs::SpriteRenderer>)
        {
            ++chunks;
            rows += count;

            for (std::uint32_t local = 0; local < count; ++local)
            {
                EXPECT_TRUE(world.is_enabled(run_entities[local]));
            }
        });
    ASSERT_GT(chunks, 1u);
    ASSERT_EQ(rows, kept.size());

    const std::vector<rf::core::SpriteInstance> expected = hand_scene(kept_sprites, kept);
    std::vector<rf::core::MaterialDesc> materials;
    Columns storage;
    rf::core::RenderScene scene{};
    storage.bind(scene, sprite_count, materials);
    Columns first;
    const std::uint32_t workers[] = {1u, 2u, 3u, 8u};

    for (std::uint32_t count : workers)
    {
        rf::ecs::set_extract_workers_for_test(count);
        ASSERT_EQ(rf::ecs::extract(world, scene), rf::core::EStatus::Ok);
        ASSERT_TRUE(expect_sprites(scene, expected));

        for (const ecs::Entity& disabled : entities)
        {
            if (world.is_enabled(disabled))
            {
                continue;
            }

            for (std::uint32_t index = 0; index < scene.sprite_count; ++index)
            {
                EXPECT_NE(scene.batch_keys[index].entity_index, disabled.index);
            }
        }

        if (count == 1u)
        {
            first = storage;
        }
        else
        {
            expect_same_columns(storage, first, scene.sprite_count);
        }
    }
}

TEST(ExtractSprites, unordered_across_worker_boundary_still_sorts)
{
    ExtractWorkerGuard guard;
    const std::uint32_t workers[] = {1u, 2u, 3u, 8u};

    for (std::uint32_t count : workers)
    {
        rf::ecs::set_extract_workers_for_test(count);
        ecs::World world = count == 1u ? make_single_run_unsorted() : make_boundary_world(count);
        expect_boundary_fixture(world, count);
        expect_extract_orders_fixture(world);
    }
}
