#pragma once

#include <rf/core/EBlendMode.hpp>
#include <rf/core/texture_handle.hpp>

namespace rf::core
{
    struct MaterialDesc
    {
        TextureHandle albedo{};
        TextureHandle normal{};
        EBlendMode blend = EBlendMode::Opaque;
        float alpha_cutoff = 0.0f;
    };
} // namespace rf::core
