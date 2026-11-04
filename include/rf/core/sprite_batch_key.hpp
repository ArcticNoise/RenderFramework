#pragma once

#include <cstdint>

namespace rf::core
{
    struct SpriteBatchKey
    {
        std::uint32_t layer;
        std::uint32_t material_index;
        std::uint32_t material_generation;
        std::uint32_t entity_index;
        std::uint32_t entity_generation;
    };
} // namespace rf::core
