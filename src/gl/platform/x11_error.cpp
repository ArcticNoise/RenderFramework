#include "x11_error.hpp"

#include <X11/Xlib.h>
#include <cerrno>
#include <poll.h>

namespace
{
    int g_x_error = 0;

    int on_x_error(Display*, XErrorEvent* event)
    {
        g_x_error = event->error_code;
        return 0;
    }
} // namespace

namespace rf::platform
{
    void x11_ensure()
    {
        static bool ready = false;

        if (!ready)
        {
            XInitThreads();
            XSetErrorHandler(&on_x_error);
            ready = true;
        }
    }

    void x11_clear_error()
    {
        g_x_error = 0;
    }

    int x11_error_code()
    {
        return g_x_error;
    }

    Display* x11_open_display()
    {
        x11_ensure();

        for (int attempt = 0; attempt < 50; ++attempt)
        {
            errno = 0;
            Display* const display = XOpenDisplay(nullptr);

            if (display != nullptr)
            {
                return display;
            }

            if (errno != ECONNRESET && errno != ECONNREFUSED && errno != EAGAIN && errno != EINTR)
            {
                return nullptr;
            }

            if (attempt + 1 < 50)
            {
                const int waited = poll(nullptr, 0, 1);
                static_cast<void>(waited);
            }
        }

        return nullptr;
    }
} // namespace rf::platform
