#pragma once

#include <cstdint>

namespace rf::core
{
    struct PipelineHandle
    {
        std::uint32_t index = 0;
        std::uint32_t generation = 0;

        constexpr bool operator==(const PipelineHandle& other) const
        {
            return index == other.index && generation == other.generation;
        }

        constexpr bool operator<(const PipelineHandle& other) const
        {
            return index < other.index || (index == other.index && generation < other.generation);
        }
    };
} // namespace rf::core
