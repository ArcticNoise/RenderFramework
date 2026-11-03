#pragma once

#include <cstdint>
#include <rf/core/material_handle.hpp>

namespace rf::core
{
    struct SpriteInstance
    {
        float x = 0.0f;
        float y = 0.0f;
        float rotation = 0.0f;
        float scale_x = 0.0f;
        float scale_y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        float uv_rect[4]{};
        float color[4]{};
        std::uint32_t layer = 0;
        MaterialHandle material{};
        std::uint32_t entity_index = 0;
        std::uint32_t entity_generation = 0;
    };
} // namespace rf::core
