#include <cstdint>
#include <rf/core/material_desc.hpp>
#include <rf/core/material_handle.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_batch_key.hpp>
#include <rf/core/sprite_color.hpp>
#include <rf/core/sprite_instance.hpp>
#include <rf/core/sprite_position.hpp>
#include <rf/core/sprite_rotation.hpp>
#include <rf/core/sprite_size.hpp>
#include <rf/core/sprite_uv.hpp>

namespace rf::core
{
    EStatus fill_materials(RenderScene& scene,
                           const MaterialDesc* source,
                           std::uint32_t count,
                           MaterialHandle* handles)
    {
        if (count > 0 && source == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (source[i].normal.generation == 0)
            {
                return EStatus::InvalidArgument;
            }
        }

        if (count > scene.material_capacity)
        {
            return EStatus::OutOfCapacity;
        }

        if (count > 0 && scene.materials == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && handles == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < count; ++i)
        {
            scene.materials[i] = source[i];
            handles[i] = MaterialHandle{i, 1};
        }

        scene.material_count = count;
        return EStatus::Ok;
    }

    EStatus fill_sprites(RenderScene& scene, const SpriteInstance* source, std::uint32_t count)
    {
        if (count > scene.sprite_capacity)
        {
            return EStatus::OutOfCapacity;
        }

        if (count > 0 && source == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && scene.positions == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && scene.sizes == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && scene.rotations == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && scene.uvs == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && scene.colors == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (count > 0 && scene.batch_keys == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < count; ++i)
        {
            const SpriteInstance& sprite = source[i];
            scene.positions[i] = SpritePosition{sprite.x, sprite.y};
            scene.sizes[i] =
                SpriteSize{sprite.scale_x, sprite.scale_y, sprite.width, sprite.height};
            store_sprite_rotation(sprite.rotation, scene.rotations[i]);
            scene.uvs[i] = SpriteUv{sprite.uv_rect[0],
                                    sprite.uv_rect[1],
                                    sprite.uv_rect[2],
                                    sprite.uv_rect[3]};
            scene.colors[i] =
                SpriteColor{sprite.color[0], sprite.color[1], sprite.color[2], sprite.color[3]};
            scene.batch_keys[i] = SpriteBatchKey{sprite.layer,
                                                 sprite.material.index,
                                                 sprite.material.generation,
                                                 sprite.entity_index,
                                                 sprite.entity_generation};
        }

        scene.sprite_count = count;
        return EStatus::Ok;
    }
} // namespace rf::core
