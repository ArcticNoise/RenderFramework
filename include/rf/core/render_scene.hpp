#pragma once

#include <cstdint>
#include <rf/core/EStatus.hpp>
#include <rf/core/camera.hpp>

namespace rf::core
{
    struct Light;
    struct MaterialDesc;
    struct MaterialHandle;
    struct SpriteInstance;

    struct RenderScene
    {
        Camera camera{};
        SpriteInstance* sprites = nullptr;
        std::uint32_t sprite_count = 0;
        std::uint32_t sprite_capacity = 0;
        Light* lights = nullptr;
        std::uint32_t light_count = 0;
        std::uint32_t light_capacity = 0;
        MaterialDesc* materials = nullptr;
        std::uint32_t material_count = 0;
        std::uint32_t material_capacity = 0;
    };

    EStatus fill_materials(RenderScene& scene,
                           const MaterialDesc* source,
                           std::uint32_t count,
                           MaterialHandle* handles);

    EStatus fill_sprites(RenderScene& scene, const SpriteInstance* source, std::uint32_t count);
} // namespace rf::core
