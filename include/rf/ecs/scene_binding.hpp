#pragma once

#include <ecs/ComponentTraits.hpp>
#include <ecs/EComponentFlags.hpp>

#include <type_traits>

namespace rf::core
{
    struct RenderScene;
} // namespace rf::core

namespace rf::ecs
{
    struct SceneBinding
    {
        rf::core::RenderScene* scene;
    };
} // namespace rf::ecs

template <>
struct ecs::ComponentTraits<rf::ecs::SceneBinding>
{
    static constexpr const char* name()
    {
        return "SceneBinding";
    }

    static constexpr ecs::EComponentFlags flags()
    {
        return ecs::EComponentFlags::Singleton;
    }
};

static_assert(std::is_trivially_copyable_v<rf::ecs::SceneBinding>);
static_assert(std::is_trivially_destructible_v<rf::ecs::SceneBinding>);
