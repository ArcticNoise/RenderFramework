#pragma once

#include <cstdint>
#include <rf/core/EBufferUse.hpp>

namespace rf::core
{
    struct BufferDesc
    {
        std::uint32_t size_bytes;
        EBufferUse use;
    };
} // namespace rf::core
