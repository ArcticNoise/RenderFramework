#include <ecs/ecs.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <rf/ecs/module_info.hpp>

struct RfSpriteLayer
{
    std::uint32_t layer;
};
ECS_COMPONENT(RfSpriteLayer);

struct RfSeenSprites
{
    std::uint32_t count;
    float dt;
    ecs::EntityIndex index;
    ecs::EntityGeneration generation;
    std::uint32_t layer_sum;
};
ECS_COMPONENT_SINGLETON(RfSeenSprites);

struct RfCountSprites
{
    ECS_SYSTEM(RfCountSprites, ecs::EPhase::Late);

    using Reads = ecs::Reads<RfSpriteLayer, RfSeenSprites>;
    using Writes = ecs::Writes<RfSeenSprites>;

    void update(ecs::SystemContext& ctx)
    {
        std::uint32_t count = 0;
        std::uint32_t layer_sum = 0;
        ecs::EntityIndex index = 0;
        ecs::EntityGeneration generation = 0;

        ctx.each(
            [&](ecs::Entity entity, const RfSpriteLayer& sprite)
            {
                ++count;
                layer_sum += sprite.layer;
                index = entity.index;
                generation = entity.generation;
            });

        RfSeenSprites* seen = ctx.world().singleton_mut<RfSeenSprites>();

        if (seen == nullptr)
        {
            return;
        }

        seen->count = count;
        seen->dt = ctx.dt();
        seen->index = index;
        seen->generation = generation;
        seen->layer_sum = layer_sum;
    }
};

struct RfStampLayer
{
    ECS_SYSTEM(RfStampLayer, ecs::EPhase::Update);

    using Writes = ecs::Writes<RfSpriteLayer>;

    void update(ecs::SystemContext& ctx)
    {
        ctx.each(
            [](ecs::Entity, RfSpriteLayer& sprite)
            {
                sprite.layer = 7;
            });
    }
};

struct RfQuerySingleton
{
    ECS_SYSTEM(RfQuerySingleton, ecs::EPhase::Late);

    using Reads = ecs::Reads<RfSeenSprites>;

    void update(ecs::SystemContext& ctx)
    {
        ctx.each(
            [](ecs::Entity, const RfSeenSprites&)
            {
            });
    }
};

struct RfBefore;

struct RfAfter
{
    ECS_SYSTEM(RfAfter, ecs::EPhase::Late);

    using DependsOn = ecs::DependsOn<RfBefore>;

    void update(ecs::SystemContext& ctx)
    {
        static_cast<void>(ctx);
    }
};

struct RfBefore
{
    ECS_SYSTEM(RfBefore, ecs::EPhase::Late);

    using DependsOn = ecs::DependsOn<RfAfter>;

    void update(ecs::SystemContext& ctx)
    {
        static_cast<void>(ctx);
    }
};

namespace
{
    ecs::EStatus register_render_world(ecs::World& world, bool with_stamp)
    {
        const ecs::EStatus layer = world.register_component<RfSpriteLayer>();

        if (layer != ecs::EStatus::Ok)
        {
            return layer;
        }

        const ecs::EStatus seen = world.register_component<RfSeenSprites>();

        if (seen != ecs::EStatus::Ok)
        {
            return seen;
        }

        if (with_stamp)
        {
            const ecs::EStatus stamp = world.register_system<RfStampLayer>();

            if (stamp != ecs::EStatus::Ok)
            {
                return stamp;
            }
        }

        return world.register_system<RfCountSprites>();
    }

    RfSeenSprites unset_seen()
    {
        RfSeenSprites seen{};
        seen.count = 0xffffffffu;
        seen.dt = -1.f;
        seen.index = 0;
        seen.generation = 0xffffffffu;
        seen.layer_sum = 0xffffffffu;
        return seen;
    }

    const RfSeenSprites* prepare(ecs::World& world,
                                 bool with_stamp,
                                 float dt,
                                 std::uint32_t sprites)
    {
        EXPECT_EQ(register_render_world(world, with_stamp), ecs::EStatus::Ok);
        EXPECT_EQ(world.build(), ecs::EStatus::Ok);
        EXPECT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

        for (std::uint32_t i = 0; i < sprites; ++i)
        {
            const ecs::Entity entity = world.create();
            EXPECT_FALSE(entity.is_null());
            EXPECT_EQ(world.add<RfSpriteLayer>(entity, RfSpriteLayer{i + 1}), ecs::EStatus::Ok);
        }

        EXPECT_EQ(world.update(dt), ecs::EStatus::Ok);
        EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
        EXPECT_STREQ(world.last_error(), "");
        return world.singleton<RfSeenSprites>();
    }
} // namespace

TEST(LateRenderSystem, empty_world_records_zero_and_dt)
{
    EXPECT_STREQ(rf::ecs::ModuleInfo::name(), "Rendering.ECS");

    ecs::World world;
    const RfSeenSprites* seen = prepare(world, false, 0.f, 0);
    ASSERT_NE(seen, nullptr);
    EXPECT_EQ(seen->count, 0u);
    EXPECT_FLOAT_EQ(seen->dt, 0.f);
    EXPECT_EQ(seen->index, 0u);
    EXPECT_EQ(seen->generation, 0u);
    EXPECT_EQ(seen->layer_sum, 0u);
    EXPECT_EQ(world.living_count(), 0u);
}

TEST(LateRenderSystem, one_sprite_copies_entity_identity)
{
    ecs::World world;
    ASSERT_EQ(register_render_world(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

    const ecs::Entity entity = world.create();
    ASSERT_FALSE(entity.is_null());
    EXPECT_EQ(entity.generation, 0u);
    EXPECT_NE(entity.index, 0u);
    EXPECT_TRUE(entity == entity);
    EXPECT_FALSE(entity == ecs::kNullEntity);
    EXPECT_TRUE(ecs::kNullEntity.is_null());
    EXPECT_EQ(ecs::kNullEntity.index, 0u);
    EXPECT_LT(ecs::kNullEntity, entity);
    ASSERT_EQ(world.add<RfSpriteLayer>(entity, RfSpriteLayer{4}), ecs::EStatus::Ok);
    ASSERT_TRUE(world.alive(entity));

    ASSERT_EQ(world.update(0.25f), ecs::EStatus::Ok);
    const RfSeenSprites* seen = world.singleton<RfSeenSprites>();
    ASSERT_NE(seen, nullptr);
    EXPECT_EQ(seen->count, 1u);
    EXPECT_FLOAT_EQ(seen->dt, 0.25f);
    EXPECT_EQ(seen->index, entity.index);
    EXPECT_EQ(seen->generation, entity.generation);
    EXPECT_EQ(seen->layer_sum, 4u);
}

TEST(LateRenderSystem, many_sprites_sum_layers)
{
    ecs::World world;
    const RfSeenSprites* seen = prepare(world, false, 1.f, 8);
    ASSERT_NE(seen, nullptr);
    EXPECT_EQ(seen->count, 8u);
    EXPECT_FLOAT_EQ(seen->dt, 1.f);
    EXPECT_EQ(seen->layer_sum, 36u);
    EXPECT_EQ(world.living_count(), 8u);
}

TEST(LateRenderSystem, late_sees_update_phase_write)
{
    ecs::World world;
    const RfSeenSprites* seen = prepare(world, true, 0.5f, 1);
    ASSERT_NE(seen, nullptr);
    EXPECT_EQ(seen->count, 1u);
    EXPECT_EQ(seen->layer_sum, 7u);
    EXPECT_FLOAT_EQ(seen->dt, 0.5f);
}

TEST(LateRenderSystem, missing_singleton_writes_nothing)
{
    ecs::World world;
    ASSERT_EQ(register_render_world(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_EQ(world.add<RfSpriteLayer>(world.create(), RfSpriteLayer{1}), ecs::EStatus::Ok);

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_FALSE(world.has_singleton<RfSeenSprites>());
    EXPECT_EQ(world.singleton<RfSeenSprites>(), nullptr);
}

TEST(LateRenderSystem, stale_entity_is_replaced_by_new_generation)
{
    ecs::World world;
    ASSERT_EQ(register_render_world(world, false), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

    const ecs::Entity stale = world.create();
    ASSERT_EQ(world.add<RfSpriteLayer>(stale, RfSpriteLayer{4}), ecs::EStatus::Ok);
    ASSERT_EQ(world.destroy(stale), ecs::EStatus::Ok);
    EXPECT_FALSE(world.alive(stale));
    EXPECT_EQ(world.destroy(stale), ecs::EStatus::InvalidEntity);

    const ecs::Entity recycled = world.create();
    ASSERT_FALSE(recycled.is_null());
    EXPECT_EQ(recycled.index, stale.index);
    EXPECT_EQ(recycled.generation, stale.generation + 1u);
    EXPECT_LT(stale, recycled);
    ASSERT_EQ(world.add<RfSpriteLayer>(recycled, RfSpriteLayer{9}), ecs::EStatus::Ok);

    ASSERT_EQ(world.update(0.125f), ecs::EStatus::Ok);
    const RfSeenSprites* seen = world.singleton<RfSeenSprites>();
    ASSERT_NE(seen, nullptr);
    EXPECT_EQ(seen->count, 1u);
    EXPECT_EQ(seen->index, recycled.index);
    EXPECT_EQ(seen->generation, recycled.generation);
    EXPECT_EQ(seen->layer_sum, 9u);
    EXPECT_FALSE(world.alive(stale));
    EXPECT_TRUE(world.alive(recycled));
}

TEST(LateRenderSystem, update_bakes_and_then_registration_is_frozen)
{
    ecs::World world;
    ASSERT_EQ(register_render_world(world, false), ecs::EStatus::Ok);

    const ecs::Result<ecs::ComponentTypeId> before = world.component_id<RfSpriteLayer>();
    EXPECT_FALSE(before.has_value());
    EXPECT_EQ(before.status(), ecs::EStatus::NotFound);
    EXPECT_STREQ(before.message(), "");
    EXPECT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::InvalidComponent);

    ASSERT_EQ(world.update(0.016f), ecs::EStatus::Ok);
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);

    const ecs::Result<ecs::ComponentTypeId> sprite_id = world.component_id<RfSpriteLayer>();
    const ecs::Result<ecs::ComponentTypeId> seen_id = world.component_id<RfSeenSprites>();
    const ecs::Result<ecs::SystemId> system_id = world.system_id<RfCountSprites>();
    ASSERT_TRUE(sprite_id.has_value());
    ASSERT_TRUE(seen_id.has_value());
    ASSERT_TRUE(system_id.has_value());
    EXPECT_EQ(sprite_id.status(), ecs::EStatus::Ok);
    EXPECT_LT(seen_id.value(), sprite_id.value());
    EXPECT_EQ(world.register_system<RfStampLayer>(), ecs::EStatus::WorldNotBuilt);
    EXPECT_EQ(world.register_component<RfSpriteLayer>(), ecs::EStatus::WorldNotBuilt);
}

TEST(LateRenderSystem, singleton_query_term_is_rejected)
{
    ecs::World world;
    ASSERT_EQ(world.register_component<RfSeenSprites>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.register_component<RfSpriteLayer>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.register_system<RfQuerySingleton>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.build(), ecs::EStatus::Ok);
    ASSERT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

    EXPECT_EQ(world.update(0.016f), ecs::EStatus::IsSingleton);
    EXPECT_EQ(world.last_status(), ecs::EStatus::IsSingleton);
    EXPECT_STREQ(world.last_error(), "RfQuerySingleton IsSingleton");

    ecs::World outside;
    ASSERT_EQ(outside.register_component<RfSeenSprites>(), ecs::EStatus::Ok);
    ASSERT_EQ(outside.register_component<RfSpriteLayer>(), ecs::EStatus::Ok);
    ASSERT_EQ(outside.build(), ecs::EStatus::Ok);
    ASSERT_EQ(outside.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

    std::uint32_t visits = 0;
    outside.query<const RfSeenSprites>().each(
        [&](ecs::Entity, const RfSeenSprites&)
        {
            ++visits;
        });
    EXPECT_EQ(visits, 0u);
    EXPECT_EQ(outside.query_count<const RfSeenSprites>(), 0u);
    EXPECT_EQ(outside.last_status(), ecs::EStatus::IsSingleton);
    EXPECT_STREQ(outside.last_error(), "IsSingleton");

    EXPECT_EQ(outside.query_count<const RfSpriteLayer>(), 0u);
    EXPECT_EQ(outside.last_status(), ecs::EStatus::Ok);
}

TEST(LateRenderSystem, dependency_cycle_reports_the_path)
{
    ecs::World world;
    ASSERT_EQ(world.register_system<RfAfter>(), ecs::EStatus::Ok);
    ASSERT_EQ(world.register_system<RfBefore>(), ecs::EStatus::Ok);
    EXPECT_EQ(world.build(), ecs::EStatus::CycleDetected);
    EXPECT_STREQ(world.last_error(), "RfAfter -> RfBefore -> RfAfter");
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
    EXPECT_EQ(world.update(0.016f), ecs::EStatus::CycleDetected);
    EXPECT_STREQ(world.last_error(), "RfAfter -> RfBefore -> RfAfter");
    EXPECT_EQ(world.last_status(), ecs::EStatus::Ok);
}

TEST(LateRenderSystem, capacity_zero_one_and_one_live_slot)
{
    const auto run = [](ecs::EntityIndex max_entities, std::uint32_t live)
    {
        ecs::WorldConfig config{};
        config.max_entities = max_entities;
        ecs::World world(config);
        ASSERT_EQ(register_render_world(world, false), ecs::EStatus::Ok);
        ASSERT_EQ(world.build(), ecs::EStatus::Ok);
        ASSERT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

        std::uint32_t created = 0;

        for (std::uint32_t i = 0; i < live + 1u; ++i)
        {
            const ecs::Entity entity = world.create();

            if (entity.is_null())
            {
                EXPECT_EQ(entity, ecs::kNullEntity);
                break;
            }

            ASSERT_EQ(world.add<RfSpriteLayer>(entity, RfSpriteLayer{1}), ecs::EStatus::Ok);
            ++created;
        }

        EXPECT_EQ(created, live);
        ASSERT_EQ(world.update(0.5f), ecs::EStatus::Ok);
        const RfSeenSprites* seen = world.singleton<RfSeenSprites>();
        ASSERT_NE(seen, nullptr);
        EXPECT_EQ(seen->count, live);
    };

    run(0, 0);
    run(1, 0);
    run(2, 1);
}

TEST(LateRenderSystem, state_hash_matches_across_thread_counts)
{
    const auto hash_of = [](std::uint32_t threads, std::uint32_t sprites) -> std::uint64_t
    {
        ecs::WorldConfig config{};
        config.thread_count = threads;
        ecs::World world(config);
        EXPECT_EQ(register_render_world(world, false), ecs::EStatus::Ok);
        EXPECT_EQ(world.build(), ecs::EStatus::Ok);
        EXPECT_EQ(world.set_singleton<RfSeenSprites>(unset_seen()), ecs::EStatus::Ok);

        for (std::uint32_t i = 0; i < sprites; ++i)
        {
            const ecs::Entity entity = world.create();
            EXPECT_FALSE(entity.is_null());
            EXPECT_EQ(world.add<RfSpriteLayer>(entity, RfSpriteLayer{i + 1}), ecs::EStatus::Ok);
        }

        const std::uint64_t before = world.state_hash();
        EXPECT_EQ(world.update(0.5f), ecs::EStatus::Ok);
        const std::uint64_t after = world.state_hash();
        EXPECT_NE(before, after);
        EXPECT_EQ(after, world.state_hash());
        return after;
    };

    const std::uint64_t one_thread = hash_of(1, 3);
    const std::uint64_t two_threads = hash_of(2, 3);
    const std::uint64_t extra_sprite = hash_of(1, 4);
    EXPECT_EQ(one_thread, two_threads);
    EXPECT_NE(one_thread, extra_sprite);
}
