#pragma once

#include <cstdint>

namespace rf::platform
{
    struct GlContextDesc
    {
        int major;
        int minor;
        bool core_profile;
        bool debug;
        bool offscreen;
        std::uint32_t offscreen_width;
        std::uint32_t offscreen_height;
    };
} // namespace rf::platform
