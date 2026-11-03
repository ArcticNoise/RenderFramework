#pragma once

#include <cstdint>

namespace rf::core
{
    enum class EStatus : std::uint8_t
    {
        Ok = 0,
        InvalidArgument,
        OutOfMemory,
        OutOfCapacity,
        StaleHandle,
        Unsupported,
        BackendFailure,
    };
} // namespace rf::core
