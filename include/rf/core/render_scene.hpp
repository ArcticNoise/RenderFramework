#pragma once

#include <cstdint>
#include <rf/core/EStatus.hpp>
#include <rf/core/camera.hpp>

namespace rf::core
{
    struct Light;
    struct MaterialDesc;
    struct MaterialHandle;
    struct SpriteBatchKey;
    struct SpriteColor;
    struct SpriteInstance;
    struct SpritePosition;
    struct SpriteRotation;
    struct SpriteSize;
    struct SpriteUv;

    struct RenderScene
    {
        Camera camera{};
        SpritePosition* positions = nullptr;
        SpriteSize* sizes = nullptr;
        SpriteRotation* rotations = nullptr;
        SpriteUv* uvs = nullptr;
        SpriteColor* colors = nullptr;
        SpriteBatchKey* batch_keys = nullptr;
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
