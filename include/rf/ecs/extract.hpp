#pragma once

#include <rf/core/EStatus.hpp>

namespace ecs
{
    class World;
} // namespace ecs

namespace rf::core
{
    struct RenderScene;
} // namespace rf::core

namespace rf::ecs
{
    rf::core::EStatus extract(::ecs::World& world, rf::core::RenderScene& scene);
} // namespace rf::ecs
