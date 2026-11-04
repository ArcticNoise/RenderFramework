#pragma once

#include <X11/Xlib.h>

namespace rf::platform
{
    // The default X error handler aborts the process. Install one that records the code.
    void x11_ensure();
    void x11_clear_error();
    int x11_error_code();
    // Retries while the server resets after its last client disconnects.
    Display* x11_open_display();
} // namespace rf::platform
