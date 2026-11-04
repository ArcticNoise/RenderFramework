#pragma once

#include <cstdint>

namespace rf::core
{
    enum class EBufferUse : std::uint8_t
    {
        Vertex = 1,
        Index,
        Uniform,
    };
} // namespace rf::core
