#include <ecs/Entity.hpp>
#include <ecs/World.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_instance.hpp>
#include <rf/ecs/extract.hpp>
#include <rf/ecs/sprite_renderer.hpp>

namespace
{
    rf::core::SpriteInstance sprite_instance(ecs::Entity entity,
                                             const rf::ecs::SpriteRenderer& sprite)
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

    bool sprite_identity_less(const rf::core::SpriteInstance& left,
                              const rf::core::SpriteInstance& right)
    {
        if (left.entity_index != right.entity_index)
        {
            return left.entity_index < right.entity_index;
        }

        return left.entity_generation < right.entity_generation;
    }

    bool identity_ordered(const rf::core::SpriteInstance* sprites, std::uint32_t count)
    {
        for (std::uint32_t index = 1; index < count; ++index)
        {
            if (sprite_identity_less(sprites[index], sprites[index - 1]))
            {
                return false;
            }
        }

        return true;
    }
} // namespace

namespace rf::ecs
{
    rf::core::EStatus extract(::ecs::World& world, rf::core::RenderScene& scene)
    {
        const std::size_t found = world.query<const SpriteRenderer>().count();

        if (found > scene.sprite_capacity)
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (found > 0 && scene.sprites == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        std::uint32_t written = 0;
        world.query<const SpriteRenderer>().each(
            [&](::ecs::Entity entity, const SpriteRenderer& sprite)
            {
                scene.sprites[written] = sprite_instance(entity, sprite);
                ++written;
            });

        if (written > 1u && !identity_ordered(scene.sprites, written))
        {
            std::stable_sort(scene.sprites, scene.sprites + written, sprite_identity_less);
        }

        scene.sprite_count = written;
        return rf::core::EStatus::Ok;
    }
} // namespace rf::ecs
