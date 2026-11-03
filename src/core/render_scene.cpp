#include <cstdint>
#include <rf/core/material_desc.hpp>
#include <rf/core/material_handle.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_instance.hpp>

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

        if (count > 0 && scene.sprites == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < count; ++i)
        {
            scene.sprites[i] = source[i];
        }

        scene.sprite_count = count;
        return EStatus::Ok;
    }
} // namespace rf::core
