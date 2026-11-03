#pragma once

#include <cstdint>
#include <rf/core/material_handle.hpp>
#include <rf/core/pipeline_handle.hpp>
#include <rf/core/sort_key.hpp>

namespace rf::core
{
    struct DrawSpritesCommand
    {
        SortKey sort_key;
        PipelineHandle pipeline;
        MaterialHandle material;
        std::uint32_t first_instance;
        std::uint32_t instance_count;
    };
} // namespace rf::core
