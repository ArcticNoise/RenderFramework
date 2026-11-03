#pragma once

#include <ecs/DependsOn.hpp>
#include <ecs/EPhase.hpp>
#include <ecs/Excludes.hpp>
#include <ecs/Reads.hpp>
#include <ecs/Writes.hpp>

#include <rf/ecs/scene_binding.hpp>
#include <rf/ecs/sprite_renderer.hpp>

namespace ecs
{
    class SystemContext;
} // namespace ecs

namespace rf::ecs
{
    struct ExtractSprites
    {
        static constexpr const char* ecs_name = "ExtractSprites";
        static constexpr ::ecs::EPhase phase = ::ecs::EPhase::Late;

        using Reads = ::ecs::Reads<SpriteRenderer, SceneBinding>;
        using Writes = ::ecs::Writes<>;
        using Excludes = ::ecs::Excludes<>;
        using DependsOn = ::ecs::DependsOn<>;

        void update(::ecs::SystemContext& ctx);
    };
} // namespace rf::ecs
