#include "event_queue.hpp"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cstdint>
#include <cstdlib>
#include <rf/platform/EEventType.hpp>
#include <rf/platform/EKey.hpp>
#include <rf/platform/EMouseButton.hpp>
#include <rf/platform/event.hpp>
#include <rf/platform/window.hpp>
#include <rf/platform/window_desc.hpp>

namespace
{
    int g_x_error = 0;

    int on_x_error(Display*, XErrorEvent* event)
    {
        g_x_error = event->error_code;
        return 0;
    }

    void ensure_xlib()
    {
        static bool ready = false;

        if (!ready)
        {
            XInitThreads();
            XSetErrorHandler(&on_x_error);
            ready = true;
        }
    }

    rf::platform::EKey key_from_keysym(KeySym symbol)
    {
        if (symbol >= XK_a && symbol <= XK_z)
        {
            const auto offset = static_cast<std::uint16_t>(symbol - XK_a);
            return static_cast<rf::platform::EKey>(
                static_cast<std::uint16_t>(rf::platform::EKey::A) + offset);
        }

        if (symbol >= XK_A && symbol <= XK_Z)
        {
            const auto offset = static_cast<std::uint16_t>(symbol - XK_A);
            return static_cast<rf::platform::EKey>(
                static_cast<std::uint16_t>(rf::platform::EKey::A) + offset);
        }

        if (symbol >= XK_0 && symbol <= XK_9)
        {
            const auto offset = static_cast<std::uint16_t>(symbol - XK_0);
            return static_cast<rf::platform::EKey>(
                static_cast<std::uint16_t>(rf::platform::EKey::Digit0) + offset);
        }

        switch (symbol)
        {
        case XK_Left:
            return rf::platform::EKey::Left;
        case XK_Right:
            return rf::platform::EKey::Right;
        case XK_Up:
            return rf::platform::EKey::Up;
        case XK_Down:
            return rf::platform::EKey::Down;
        case XK_Escape:
            return rf::platform::EKey::Escape;
        case XK_Shift_L:
        case XK_Shift_R:
            return rf::platform::EKey::Shift;
        case XK_Control_L:
        case XK_Control_R:
            return rf::platform::EKey::Control;
        case XK_Alt_L:
        case XK_Alt_R:
            return rf::platform::EKey::Alt;
        default:
            return rf::platform::EKey::Unknown;
        }
    }

    std::uint32_t codepoint_from_keysym(KeySym symbol)
    {
        if ((symbol >= 0x20 && symbol <= 0x7e) || (symbol >= 0xa0 && symbol <= 0xff))
        {
            return static_cast<std::uint32_t>(symbol);
        }

        if (symbol >= 0x01000000)
        {
            return static_cast<std::uint32_t>(symbol - 0x01000000);
        }

        return 0;
    }
} // namespace

namespace rf::platform
{
    struct Window::Native
    {
        EventQueue events;
        Display* display;
        ::Window xid;
        Atom wm_delete;
        std::uint32_t width;
        std::uint32_t height;
        rf::core::EStatus pump_error;

        void queue_event(const Event& event);
        void note_size(std::uint32_t next_width, std::uint32_t next_height);
        void translate_key(XKeyEvent& key);
        void translate_button(const XButtonEvent& button);
        void translate(XEvent& event);
        void release();
    };

    void Window::Native::queue_event(const Event& event)
    {
        if (pump_error != rf::core::EStatus::Ok)
        {
            return;
        }

        const rf::core::EStatus status = event_queue_push(events, event);

        if (status != rf::core::EStatus::Ok)
        {
            pump_error = status;
        }
    }

    void Window::Native::note_size(std::uint32_t next_width, std::uint32_t next_height)
    {
        if (next_width == width && next_height == height)
        {
            return;
        }

        width = next_width;
        height = next_height;
        Event event{};
        event.type = EEventType::Resize;
        event.width = next_width;
        event.height = next_height;
        queue_event(event);
    }

    void Window::Native::translate_key(XKeyEvent& key)
    {
        char buffer[8] = {};
        KeySym symbol = 0;
        const int length =
            XLookupString(&key, buffer, static_cast<int>(sizeof(buffer) - 1), &symbol, nullptr);
        Event event{};
        event.type = key.type == KeyPress ? EEventType::KeyDown : EEventType::KeyUp;
        event.key = key_from_keysym(symbol);
        queue_event(event);

        if (key.type != KeyPress)
        {
            return;
        }

        std::uint32_t codepoint = 0;

        if (length == 1)
        {
            const auto byte = static_cast<unsigned char>(buffer[0]);

            if (byte >= 0x20u)
            {
                codepoint = byte;
            }
        }
        else
        {
            codepoint = codepoint_from_keysym(symbol);
        }

        if (codepoint == 0)
        {
            return;
        }

        Event text{};
        text.type = EEventType::Text;
        text.text_codepoint = codepoint;
        queue_event(text);
    }

    void Window::Native::translate_button(const XButtonEvent& button)
    {
        EMouseButton which{};

        if (button.button == Button1)
        {
            which = EMouseButton::Left;
        }
        else if (button.button == Button2)
        {
            which = EMouseButton::Middle;
        }
        else if (button.button == Button3)
        {
            which = EMouseButton::Right;
        }
        else
        {
            return;
        }

        Event event{};
        event.type = button.type == ButtonPress ? EEventType::MouseDown : EEventType::MouseUp;
        event.button = which;
        event.mouse_x = button.x;
        event.mouse_y = button.y;
        queue_event(event);
    }

    void Window::Native::translate(XEvent& event)
    {
        if (event.type == ConfigureNotify && event.xconfigure.window == xid)
        {
            note_size(static_cast<std::uint32_t>(event.xconfigure.width),
                      static_cast<std::uint32_t>(event.xconfigure.height));
            return;
        }

        if (event.type == ClientMessage && event.xclient.window == xid &&
            static_cast<Atom>(event.xclient.data.l[0]) == wm_delete)
        {
            Event close{};
            close.type = EEventType::Close;
            queue_event(close);
            return;
        }

        if ((event.type == KeyPress || event.type == KeyRelease) && event.xkey.window == xid)
        {
            translate_key(event.xkey);
            return;
        }

        if ((event.type == ButtonPress || event.type == ButtonRelease) &&
            event.xbutton.window == xid)
        {
            translate_button(event.xbutton);
            return;
        }

        if (event.type == MotionNotify && event.xmotion.window == xid)
        {
            Event move{};
            move.type = EEventType::MouseMove;
            move.mouse_x = event.xmotion.x;
            move.mouse_y = event.xmotion.y;
            queue_event(move);
        }
    }

    void Window::Native::release()
    {
        if (display != nullptr)
        {
            if (xid != 0)
            {
                XDestroyWindow(display, xid);
                xid = 0;
            }

            XCloseDisplay(display);
            display = nullptr;
        }

        event_queue_free(events);
    }

    rf::core::EStatus Window::open_native(const WindowDesc& desc)
    {
        ensure_xlib();
        Display* const display = XOpenDisplay(nullptr);

        if (display == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        g_x_error = 0;
        auto* native = static_cast<Native*>(std::malloc(sizeof(Native)));

        if (native == nullptr)
        {
            XCloseDisplay(display);
            return rf::core::EStatus::OutOfMemory;
        }

        event_queue_init(native->events);
        native->display = display;
        native->xid = 0;
        native->wm_delete = 0;
        native->width = 0;
        native->height = 0;
        native->pump_error = rf::core::EStatus::Ok;

        const int screen = DefaultScreen(display);
        XSetWindowAttributes attributes{};
        attributes.event_mask = StructureNotifyMask | KeyPressMask | KeyReleaseMask |
                                ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
        attributes.background_pixel = BlackPixel(display, screen);
        const ::Window xid = XCreateWindow(display,
                                           RootWindow(display, screen),
                                           0,
                                           0,
                                           desc.width,
                                           desc.height,
                                           0,
                                           CopyFromParent,
                                           InputOutput,
                                           CopyFromParent,
                                           CWEventMask | CWBackPixel,
                                           &attributes);

        if (xid == 0)
        {
            native->release();
            std::free(native);
            return rf::core::EStatus::BackendFailure;
        }

        native->xid = xid;
        native->wm_delete = XInternAtom(display, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(display, xid, &native->wm_delete, 1);
        XSizeHints hints{};
        hints.flags = PSize;
        hints.width = static_cast<int>(desc.width);
        hints.height = static_cast<int>(desc.height);
        Xutf8SetWMProperties(display,
                             xid,
                             desc.title,
                             desc.title,
                             nullptr,
                             0,
                             &hints,
                             nullptr,
                             nullptr);

        if (desc.visible)
        {
            XMapWindow(display, xid);
        }

        XSync(display, False);

        if (g_x_error != 0 || native->pump_error != rf::core::EStatus::Ok)
        {
            const rf::core::EStatus status = native->pump_error != rf::core::EStatus::Ok
                                                 ? native->pump_error
                                                 : rf::core::EStatus::BackendFailure;
            native->release();
            std::free(native);
            return status;
        }

        native->note_size(desc.width, desc.height);

        if (native->pump_error != rf::core::EStatus::Ok)
        {
            const rf::core::EStatus status = native->pump_error;
            native->release();
            std::free(native);
            return status;
        }

        native_ = native;
        return rf::core::EStatus::Ok;
    }

    void Window::close_native()
    {
        if (native_ == nullptr)
        {
            return;
        }

        native_->release();
        std::free(native_);
        native_ = nullptr;
    }

    rf::core::EStatus Window::pump_native()
    {
        if (native_->pump_error != rf::core::EStatus::Ok)
        {
            const rf::core::EStatus status = native_->pump_error;
            native_->pump_error = rf::core::EStatus::Ok;
            return status;
        }

        while (XPending(native_->display) > 0)
        {
            const rf::core::EStatus reserved = event_queue_reserve(native_->events, 2);

            if (reserved != rf::core::EStatus::Ok)
            {
                return reserved;
            }

            XEvent event{};
            XNextEvent(native_->display, &event);
            native_->translate(event);
        }

        if (native_->pump_error != rf::core::EStatus::Ok)
        {
            const rf::core::EStatus status = native_->pump_error;
            native_->pump_error = rf::core::EStatus::Ok;
            return status;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus Window::drain_native(Event* out, std::uint32_t capacity, std::uint32_t& count)
    {
        return event_queue_drain(native_->events, out, capacity, count);
    }
} // namespace rf::platform
