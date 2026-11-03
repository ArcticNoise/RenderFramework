#pragma once

#include <rf/core/EStatus.hpp>

namespace rf::core
{
    struct BuildDesc;
    struct CommandStream;
    struct RenderScene;

    EStatus build_commands(const RenderScene& scene, const BuildDesc& desc, CommandStream& out);
} // namespace rf::core
