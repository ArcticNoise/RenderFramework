#include "utf8.hpp"

namespace
{
    bool continuation(unsigned char byte)
    {
        return byte >= 0x80u && byte < 0xC0u;
    }
} // namespace

namespace rf::platform
{
    bool utf8_valid(const char* text)
    {
        const auto* bytes = reinterpret_cast<const unsigned char*>(text);

        while (*bytes != 0)
        {
            const unsigned char lead = *bytes;

            if (lead <= 0x7Fu)
            {
                ++bytes;
            }
            else if (lead >= 0xC2u && lead <= 0xDFu)
            {
                if (!continuation(bytes[1]))
                {
                    return false;
                }

                bytes += 2;
            }
            else if (lead == 0xE0u)
            {
                if (bytes[1] < 0xA0u || bytes[1] > 0xBFu || !continuation(bytes[2]))
                {
                    return false;
                }

                bytes += 3;
            }
            else if ((lead >= 0xE1u && lead <= 0xECu) || lead == 0xEEu || lead == 0xEFu)
            {
                if (!continuation(bytes[1]) || !continuation(bytes[2]))
                {
                    return false;
                }

                bytes += 3;
            }
            else if (lead == 0xEDu)
            {
                if (bytes[1] < 0x80u || bytes[1] > 0x9Fu || !continuation(bytes[2]))
                {
                    return false;
                }

                bytes += 3;
            }
            else if (lead == 0xF0u)
            {
                if (bytes[1] < 0x90u || bytes[1] > 0xBFu || !continuation(bytes[2]) ||
                    !continuation(bytes[3]))
                {
                    return false;
                }

                bytes += 4;
            }
            else if (lead >= 0xF1u && lead <= 0xF3u)
            {
                if (!continuation(bytes[1]) || !continuation(bytes[2]) || !continuation(bytes[3]))
                {
                    return false;
                }

                bytes += 4;
            }
            else if (lead == 0xF4u)
            {
                if (bytes[1] < 0x80u || bytes[1] > 0x8Fu || !continuation(bytes[2]) ||
                    !continuation(bytes[3]))
                {
                    return false;
                }

                bytes += 4;
            }
            else
            {
                return false;
            }
        }

        return true;
    }
} // namespace rf::platform
