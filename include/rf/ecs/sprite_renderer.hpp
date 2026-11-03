#pragma once

#include <ecs/ComponentTraits.hpp>
#include <ecs/EComponentFlags.hpp>

#include <cstdint>
#include <rf/core/material_handle.hpp>
#include <type_traits>

namespace rf::ecs
{
    struct SpriteRenderer
    {
        float x, y;
        float rotation;
        float scale_x, scale_y;
        float width, height;
        float uv_rect[4];
        float color[4];
        std::uint32_t layer;
        rf::core::MaterialHandle material;
    };
} // namespace rf::ecs

template <>
struct ecs::ComponentTraits<rf::ecs::SpriteRenderer>
{
    static constexpr const char* name()
    {
        return "SpriteRenderer";
    }

    static constexpr ecs::EComponentFlags flags()
    {
        return ecs::EComponentFlags::None;
    }
};

static_assert(std::is_trivially_copyable_v<rf::ecs::SpriteRenderer>);
static_assert(std::is_trivially_destructible_v<rf::ecs::SpriteRenderer>);
