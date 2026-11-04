#include "event_queue.hpp"
#include "win32_lean.hpp"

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
    constexpr wchar_t k_class_name[] = L"rf.platform.Window";
    // IDC_ARROW. The macro is MAKEINTRESOURCEA unless UNICODE is defined.
    constexpr WORD k_idc_arrow = 32512;

    rf::platform::EKey key_from_vk(WPARAM vk)
    {
        const auto code = static_cast<std::uint32_t>(vk);

        if (code >= static_cast<std::uint32_t>('A') && code <= static_cast<std::uint32_t>('Z'))
        {
            const auto offset = static_cast<std::uint16_t>(code - static_cast<std::uint32_t>('A'));
            return static_cast<rf::platform::EKey>(
                static_cast<std::uint16_t>(rf::platform::EKey::A) + offset);
        }

        if (code >= static_cast<std::uint32_t>('0') && code <= static_cast<std::uint32_t>('9'))
        {
            const auto offset = static_cast<std::uint16_t>(code - static_cast<std::uint32_t>('0'));
            return static_cast<rf::platform::EKey>(
                static_cast<std::uint16_t>(rf::platform::EKey::Digit0) + offset);
        }

        switch (code)
        {
        case VK_LEFT:
            return rf::platform::EKey::Left;
        case VK_RIGHT:
            return rf::platform::EKey::Right;
        case VK_UP:
            return rf::platform::EKey::Up;
        case VK_DOWN:
            return rf::platform::EKey::Down;
        case VK_ESCAPE:
            return rf::platform::EKey::Escape;
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
            return rf::platform::EKey::Shift;
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
            return rf::platform::EKey::Control;
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
            return rf::platform::EKey::Alt;
        default:
            return rf::platform::EKey::Unknown;
        }
    }

    ATOM ensure_class(WNDPROC proc)
    {
        static ATOM atom = 0;

        if (atom != 0)
        {
            return atom;
        }

        WNDCLASSEXW cls{};
        cls.cbSize = static_cast<UINT>(sizeof(cls));
        cls.lpfnWndProc = proc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(k_idc_arrow));
        cls.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW + 1));
        cls.lpszClassName = k_class_name;
        atom = RegisterClassExW(&cls);
        return atom;
    }

    rf::core::EStatus widen_title(const char* title, wchar_t*& out)
    {
        out = nullptr;
        const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title, -1, nullptr, 0);

        if (chars <= 0)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        auto* wide =
            static_cast<wchar_t*>(std::malloc(sizeof(wchar_t) * static_cast<std::size_t>(chars)));

        if (wide == nullptr)
        {
            return rf::core::EStatus::OutOfMemory;
        }

        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title, -1, wide, chars) != chars)
        {
            std::free(wide);
            return rf::core::EStatus::InvalidArgument;
        }

        out = wide;
        return rf::core::EStatus::Ok;
    }
} // namespace

namespace rf::platform
{
    struct Window::Native
    {
        EventQueue events;
        HWND hwnd;
        std::uint32_t width;
        std::uint32_t height;
        std::uint16_t high_surrogate;
        bool has_surrogate;
        rf::core::EStatus pump_error;

        void queue_event(const Event& event);
        void note_size(std::uint32_t next_width, std::uint32_t next_height);
        void queue_key(bool down, WPARAM vk);
        void queue_text(std::uint32_t codepoint);
        void queue_char(std::uint32_t unit);
        void queue_mouse(EEventType type, EMouseButton button, LPARAM lparam);
        LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam);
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

    void Window::Native::queue_key(bool down, WPARAM vk)
    {
        Event event{};
        event.type = down ? EEventType::KeyDown : EEventType::KeyUp;
        event.key = key_from_vk(vk);
        queue_event(event);
    }

    void Window::Native::queue_text(std::uint32_t codepoint)
    {
        Event event{};
        event.type = EEventType::Text;
        event.text_codepoint = codepoint;
        queue_event(event);
    }

    void Window::Native::queue_char(std::uint32_t unit)
    {
        if (has_surrogate)
        {
            has_surrogate = false;

            if (unit >= 0xDC00u && unit <= 0xDFFFu)
            {
                const std::uint32_t high = high_surrogate;
                const std::uint32_t codepoint =
                    0x10000u + (((high - 0xD800u) << 10u) | (unit - 0xDC00u));
                queue_text(codepoint);
                return;
            }
        }

        if (unit >= 0xD800u && unit <= 0xDBFFu)
        {
            high_surrogate = static_cast<std::uint16_t>(unit);
            has_surrogate = true;
            return;
        }

        if (unit >= 0x20u && unit < 0xD800u)
        {
            queue_text(unit);
        }
    }

    void Window::Native::queue_mouse(EEventType type, EMouseButton button, LPARAM lparam)
    {
        Event event{};
        event.type = type;
        event.button = button;
        event.mouse_x = static_cast<std::int32_t>(static_cast<short>(LOWORD(lparam)));
        event.mouse_y = static_cast<std::int32_t>(static_cast<short>(HIWORD(lparam)));
        queue_event(event);
    }

    LRESULT Window::Native::handle(UINT message, WPARAM wparam, LPARAM lparam)
    {
        switch (message)
        {
        case WM_CLOSE:
        {
            Event event{};
            event.type = EEventType::Close;
            queue_event(event);
            return 0;
        }
        case WM_SIZE:
            note_size(static_cast<std::uint32_t>(LOWORD(lparam)),
                      static_cast<std::uint32_t>(HIWORD(lparam)));
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            queue_key(true, wparam);
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            queue_key(false, wparam);
            return 0;
        case WM_CHAR:
        case WM_SYSCHAR:
            queue_char(static_cast<std::uint32_t>(wparam));
            return 0;
        case WM_MOUSEMOVE:
            queue_mouse(EEventType::MouseMove, EMouseButton{}, lparam);
            return 0;
        case WM_LBUTTONDOWN:
            queue_mouse(EEventType::MouseDown, EMouseButton::Left, lparam);
            return 0;
        case WM_LBUTTONUP:
            queue_mouse(EEventType::MouseUp, EMouseButton::Left, lparam);
            return 0;
        case WM_MBUTTONDOWN:
            queue_mouse(EEventType::MouseDown, EMouseButton::Middle, lparam);
            return 0;
        case WM_MBUTTONUP:
            queue_mouse(EEventType::MouseUp, EMouseButton::Middle, lparam);
            return 0;
        case WM_RBUTTONDOWN:
            queue_mouse(EEventType::MouseDown, EMouseButton::Right, lparam);
            return 0;
        case WM_RBUTTONUP:
            queue_mouse(EEventType::MouseUp, EMouseButton::Right, lparam);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wparam, lparam);
        }
    }

    void Window::Native::release()
    {
        if (hwnd != nullptr)
        {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }

        event_queue_free(events);
    }

    rf::core::EStatus Window::open_native(const WindowDesc& desc)
    {
        struct Proc
        {
            static LRESULT CALLBACK thunk(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
            {
                if (message == WM_NCCREATE)
                {
                    auto* created = reinterpret_cast<CREATESTRUCTW*>(lparam);
                    SetWindowLongPtrW(hwnd,
                                      GWLP_USERDATA,
                                      reinterpret_cast<LONG_PTR>(created->lpCreateParams));
                    return DefWindowProcW(hwnd, message, wparam, lparam);
                }

                auto* native = reinterpret_cast<Native*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

                if (native == nullptr)
                {
                    return DefWindowProcW(hwnd, message, wparam, lparam);
                }

                native->hwnd = hwnd;
                return native->handle(message, wparam, lparam);
            }
        };

        if (ensure_class(&Proc::thunk) == 0)
        {
            return rf::core::EStatus::BackendFailure;
        }

        wchar_t* wide = nullptr;
        const rf::core::EStatus title = widen_title(desc.title, wide);

        if (title != rf::core::EStatus::Ok)
        {
            return title;
        }

        auto* native = static_cast<Native*>(std::malloc(sizeof(Native)));

        if (native == nullptr)
        {
            std::free(wide);
            return rf::core::EStatus::OutOfMemory;
        }

        event_queue_init(native->events);
        native->hwnd = nullptr;
        native->width = 0;
        native->height = 0;
        native->high_surrogate = 0;
        native->has_surrogate = false;
        native->pump_error = rf::core::EStatus::Ok;

        DWORD style = WS_OVERLAPPEDWINDOW;

        if (desc.visible)
        {
            style |= WS_VISIBLE;
        }

        RECT rect{};
        rect.right = static_cast<LONG>(desc.width);
        rect.bottom = static_cast<LONG>(desc.height);
        const BOOL adjusted = AdjustWindowRectEx(&rect, style, FALSE, 0);

        if (adjusted == FALSE)
        {
            std::free(wide);
            event_queue_free(native->events);
            std::free(native);
            return rf::core::EStatus::BackendFailure;
        }

        const HWND hwnd = CreateWindowExW(0,
                                          k_class_name,
                                          wide,
                                          style,
                                          CW_USEDEFAULT,
                                          CW_USEDEFAULT,
                                          static_cast<int>(rect.right - rect.left),
                                          static_cast<int>(rect.bottom - rect.top),
                                          nullptr,
                                          nullptr,
                                          GetModuleHandleW(nullptr),
                                          native);
        std::free(wide);

        if (hwnd == nullptr || native->pump_error != rf::core::EStatus::Ok)
        {
            const rf::core::EStatus status =
                hwnd == nullptr ? rf::core::EStatus::BackendFailure : native->pump_error;
            native->hwnd = hwnd;
            native->release();
            std::free(native);
            return status;
        }

        native->hwnd = hwnd;

        if (native->events.count == 0)
        {
            native->note_size(desc.width, desc.height);
        }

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

        MSG message;

        while (PeekMessageW(&message, native_->hwnd, 0, 0, PM_REMOVE) != FALSE)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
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
