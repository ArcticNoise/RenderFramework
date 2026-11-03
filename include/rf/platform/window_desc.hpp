#pragma once

#include <cstdint>

namespace rf::platform
{
    struct WindowDesc
    {
        const char* title;
        std::uint32_t width;
        std::uint32_t height;
        bool visible;
    };
} // namespace rf::platform
