#pragma once

#include <rf/macros.hpp>

namespace rf
{
    struct Version
    {
        int major;
        int minor;
        int patch;

        static constexpr Version current()
        {
            return Version{RF_VERSION_MAJOR, RF_VERSION_MINOR, RF_VERSION_PATCH};
        }

        constexpr bool operator==(const Version& other) const
        {
            return major == other.major && minor == other.minor && patch == other.patch;
        }
    };
} // namespace rf
