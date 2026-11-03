#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <rf/platform/EEventType.hpp>
#include <rf/platform/EKey.hpp>
#include <rf/platform/EMouseButton.hpp>
#include <rf/platform/event.hpp>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>
#include <rf/platform/window.hpp>
#include <rf/platform/window_desc.hpp>
#include <rf/rf.hpp>
#include <string>
#include <system_error>
#include <type_traits>

namespace
{
    bool display_is_set()
    {
#if defined(_WIN32)
        return true;
#else
        const char* display = std::getenv("DISPLAY");
        return display != nullptr && display[0] != '\0';
#endif
    }

#define RF_SKIP_WITHOUT_DISPLAY()                                                                  \
    do                                                                                             \
    {                                                                                              \
        if (!display_is_set())                                                                     \
        {                                                                                          \
            GTEST_SKIP() << "DISPLAY is unset";                                                    \
        }                                                                                          \
    } while (false)

    rf::platform::WindowDesc hidden_desc(std::uint32_t width, std::uint32_t height)
    {
        rf::platform::WindowDesc desc{};
        desc.title = "rf";
        desc.width = width;
        desc.height = height;
        desc.visible = false;
        return desc;
    }

    rf::platform::GlContextDesc context_desc(int major, int minor, bool core, bool offscreen)
    {
        rf::platform::GlContextDesc desc{};
        desc.major = major;
        desc.minor = minor;
        desc.core_profile = core;
        desc.debug = false;
        desc.offscreen = offscreen;
        desc.offscreen_width = 64;
        desc.offscreen_height = 64;
        return desc;
    }

    bool include_line_pulls_platform(const std::string& line)
    {
        const std::string::size_type include = line.find("#include");

        if (include == std::string::npos)
        {
            return false;
        }

        const std::string rest = line.substr(include);
        return rest.find("X11/") != std::string::npos || rest.find("GL/") != std::string::npos ||
               rest.find("windows.h") != std::string::npos ||
               rest.find("Windows.h") != std::string::npos ||
               rest.find("glx.h") != std::string::npos ||
               rest.find("wglext.h") != std::string::npos;
    }
} // namespace

TEST(PlatformHeaders, public_headers_do_not_include_x11_or_gl)
{
    std::filesystem::path here{__FILE__};

    std::error_code path_error;

    if (here.is_relative())
    {
        here = std::filesystem::absolute(here, path_error);
        ASSERT_FALSE(path_error);
    }

    std::filesystem::path include_rf;

    for (std::filesystem::path dir = here.parent_path(); !dir.empty() && dir != dir.root_path();
         dir = dir.parent_path())
    {
        const std::filesystem::path candidate = dir / "include" / "rf";
        std::error_code directory_error;

        if (std::filesystem::is_directory(candidate, directory_error) && !directory_error)
        {
            include_rf = candidate;
            break;
        }
    }

    ASSERT_FALSE(include_rf.empty());

    std::error_code error;
    const std::filesystem::recursive_directory_iterator end;
    std::filesystem::recursive_directory_iterator it(include_rf, error);
    ASSERT_FALSE(error);

    std::uint32_t headers = 0;

    for (; it != end; it.increment(error))
    {
        ASSERT_FALSE(error);
        std::error_code file_error;

        if (!it->is_regular_file(file_error) || file_error)
        {
            continue;
        }

        const std::filesystem::path path = it->path();

        if (path.extension() != ".hpp" && path.extension() != ".h")
        {
            continue;
        }

        ++headers;
        std::ifstream input(path);
        ASSERT_TRUE(input.is_open()) << path.string();
        std::string line;

        while (std::getline(input, line))
        {
            EXPECT_FALSE(include_line_pulls_platform(line)) << path.string() << ": " << line;
        }
    }

    EXPECT_GT(headers, 0u);
}

TEST(Event, records_match_the_contract)
{
    static_assert(std::is_trivially_copyable_v<rf::platform::Event>);
    static_assert(std::is_trivially_destructible_v<rf::platform::Event>);
    static_assert(std::is_trivially_copyable_v<rf::platform::WindowDesc>);
    static_assert(std::is_trivially_destructible_v<rf::platform::WindowDesc>);
    static_assert(std::is_trivially_copyable_v<rf::platform::GlContextDesc>);
    static_assert(std::is_trivially_destructible_v<rf::platform::GlContextDesc>);
    static_assert(!std::is_copy_constructible_v<rf::platform::Window>);
    static_assert(!std::is_copy_assignable_v<rf::platform::Window>);
    static_assert(!std::is_copy_constructible_v<rf::platform::GlContext>);
    static_assert(!std::is_copy_assignable_v<rf::platform::GlContext>);

    EXPECT_EQ(static_cast<std::uint8_t>(rf::platform::EEventType::Close), 1u);
    EXPECT_EQ(static_cast<std::uint8_t>(rf::platform::EEventType::Text), 8u);
    EXPECT_EQ(static_cast<std::uint8_t>(rf::platform::EMouseButton::Left), 1u);
    EXPECT_EQ(static_cast<std::uint8_t>(rf::platform::EMouseButton::Right), 2u);
    EXPECT_EQ(static_cast<std::uint8_t>(rf::platform::EMouseButton::Middle), 3u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Unknown), 0u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::A), 1u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Z), 26u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Digit0), 27u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Digit9), 36u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Left), 37u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Right), 38u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Up), 39u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Down), 40u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Escape), 41u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Shift), 42u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Control), 43u);
    EXPECT_EQ(static_cast<std::uint16_t>(rf::platform::EKey::Alt), 44u);

    const rf::platform::Event event{};
    EXPECT_EQ(static_cast<std::uint8_t>(event.type), 0u);
    EXPECT_EQ(event.key, rf::platform::EKey::Unknown);
    EXPECT_EQ(static_cast<std::uint8_t>(event.button), 0u);
    EXPECT_EQ(event.text_codepoint, 0u);
    EXPECT_EQ(event.mouse_x, 0);
    EXPECT_EQ(event.mouse_y, 0);
    EXPECT_EQ(event.width, 0u);
    EXPECT_EQ(event.height, 0u);

    const rf::platform::WindowDesc window{};
    EXPECT_EQ(window.title, nullptr);
    EXPECT_EQ(window.width, 0u);
    EXPECT_EQ(window.height, 0u);
    EXPECT_FALSE(window.visible);

    const rf::platform::GlContextDesc context{};
    EXPECT_EQ(context.major, 0);
    EXPECT_EQ(context.minor, 0);
    EXPECT_FALSE(context.core_profile);
    EXPECT_FALSE(context.debug);
    EXPECT_FALSE(context.offscreen);
    EXPECT_EQ(context.offscreen_width, 0u);
    EXPECT_EQ(context.offscreen_height, 0u);
}

TEST(Window, rejected_desc_does_not_need_a_display)
{
    rf::platform::Window window;
    rf::platform::Event event{};
    event.width = 123;
    std::uint32_t count = 42;

    EXPECT_EQ(window.poll(&event, 1, count), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(count, 42u);
    EXPECT_EQ(event.width, 123u);
    EXPECT_EQ(window.swap(), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);

    rf::platform::WindowDesc desc = hidden_desc(64, 32);
    desc.title = nullptr;
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(window.poll(&event, 1, count), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(count, 42u);

    desc = hidden_desc(64, 32);
    desc.title = "\xff";
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);

    desc = hidden_desc(0, 32);
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);
    desc = hidden_desc(64, 0);
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);
    desc = hidden_desc(65536, 1);
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);
    desc = hidden_desc(1, 65536);
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);

    desc = hidden_desc(64, 32);
    desc.title = "\xc3";
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);
    desc.title = "\xc0\x80";
    EXPECT_EQ(window.create(desc), rf::core::EStatus::InvalidArgument);
}

TEST(Window, missing_display_is_backend_failure)
{
    if (display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is set";
    }

    rf::platform::Window window;
    EXPECT_EQ(window.create(hidden_desc(64, 32)), rf::core::EStatus::BackendFailure);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);

    rf::platform::Event event{};
    std::uint32_t count = 7;
    EXPECT_EQ(window.poll(&event, 1, count), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(count, 7u);
}

TEST(Window, hidden_window_polls_resize_and_destroys)
{
    RF_SKIP_WITHOUT_DISPLAY();

    rf::platform::Window window;
    ASSERT_EQ(window.create(hidden_desc(64, 32)), rf::core::EStatus::Ok);
    EXPECT_EQ(window.create(hidden_desc(64, 32)), rf::core::EStatus::InvalidArgument);

    std::uint32_t count = 9;
    EXPECT_EQ(window.poll(nullptr, 0, count), rf::core::EStatus::Ok);
    EXPECT_EQ(count, 0u);

    rf::platform::Event event{};
    count = 9;
    EXPECT_EQ(window.poll(nullptr, 1, count), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(count, 9u);

    ASSERT_EQ(window.poll(&event, 1, count), rf::core::EStatus::Ok);
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(event.type, rf::platform::EEventType::Resize);
    EXPECT_EQ(event.key, rf::platform::EKey::Unknown);
    EXPECT_EQ(static_cast<std::uint8_t>(event.button), 0u);
    EXPECT_EQ(event.text_codepoint, 0u);
    EXPECT_EQ(event.mouse_x, 0);
    EXPECT_EQ(event.mouse_y, 0);
    EXPECT_EQ(event.width, 64u);
    EXPECT_EQ(event.height, 32u);

    rf::platform::Event rest[8]{};
    count = 9;
    ASSERT_EQ(window.poll(rest, 8, count), rf::core::EStatus::Ok);
    EXPECT_EQ(count, 0u);

    EXPECT_EQ(window.swap(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(window.poll(&event, 1, count), rf::core::EStatus::InvalidArgument);
}

TEST(Window, empty_title_one_pixel_and_reopen)
{
    RF_SKIP_WITHOUT_DISPLAY();

    rf::platform::Window window;
    rf::platform::WindowDesc desc = hidden_desc(1, 1);
    desc.title = "";
    ASSERT_EQ(window.create(desc), rf::core::EStatus::Ok);

    rf::platform::Event event{};
    std::uint32_t count = 0;
    ASSERT_EQ(window.poll(&event, 1, count), rf::core::EStatus::Ok);
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(event.width, 1u);
    EXPECT_EQ(event.height, 1u);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);

    desc = hidden_desc(1920, 1080);
    desc.title = "caf\xc3\xa9";
    ASSERT_EQ(window.create(desc), rf::core::EStatus::Ok);
    ASSERT_EQ(window.poll(&event, 4, count), rf::core::EStatus::Ok);
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(event.type, rf::platform::EEventType::Resize);
    EXPECT_EQ(event.width, 1920u);
    EXPECT_EQ(event.height, 1080u);
    EXPECT_EQ(window.destroy(), rf::core::EStatus::Ok);
}

TEST(Window, visible_window_polls_and_many_hidden_windows)
{
    RF_SKIP_WITHOUT_DISPLAY();

    rf::platform::Window shown;
    rf::platform::WindowDesc desc = hidden_desc(80, 40);
    desc.visible = true;
    desc.title = "rf-shown";
    ASSERT_EQ(shown.create(desc), rf::core::EStatus::Ok);

    rf::platform::Event events[16]{};
    std::uint32_t count = 0;
    ASSERT_EQ(shown.poll(events, 16, count), rf::core::EStatus::Ok);
    ASSERT_GE(count, 1u);

    bool saw_resize = false;

    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (events[i].type == rf::platform::EEventType::Resize)
        {
            saw_resize = true;
            EXPECT_GT(events[i].width, 0u);
            EXPECT_GT(events[i].height, 0u);
        }
    }

    EXPECT_TRUE(saw_resize);
    EXPECT_EQ(shown.destroy(), rf::core::EStatus::Ok);

    constexpr std::uint32_t k_many = 8;
    rf::platform::Window windows[k_many];

    for (std::uint32_t i = 0; i < k_many; ++i)
    {
        ASSERT_EQ(windows[i].create(hidden_desc(16 + i, 8 + i)), rf::core::EStatus::Ok);
    }

    for (std::uint32_t i = 0; i < k_many; ++i)
    {
        rf::platform::Event event{};
        ASSERT_EQ(windows[i].poll(&event, 1, count), rf::core::EStatus::Ok);
        EXPECT_EQ(count, 1u);
        EXPECT_EQ(event.width, 16u + i);
        EXPECT_EQ(event.height, 8u + i);
    }

    for (std::uint32_t i = 0; i < k_many; ++i)
    {
        EXPECT_EQ(windows[i].destroy(), rf::core::EStatus::Ok);
    }
}

TEST(Window, move_transfers_the_native_window)
{
    RF_SKIP_WITHOUT_DISPLAY();

    rf::platform::Window source;
    ASSERT_EQ(source.create(hidden_desc(20, 10)), rf::core::EStatus::Ok);

    rf::platform::Window taken(std::move(source));
    rf::platform::Event event{};
    std::uint32_t count = 3;
    EXPECT_EQ(source.poll(&event, 1, count), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(count, 3u);
    EXPECT_EQ(source.destroy(), rf::core::EStatus::Ok);

    rf::platform::Window other;
    ASSERT_EQ(other.create(hidden_desc(4, 4)), rf::core::EStatus::Ok);
    other = std::move(taken);
    EXPECT_EQ(taken.poll(&event, 1, count), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(taken.destroy(), rf::core::EStatus::Ok);
    ASSERT_EQ(other.poll(&event, 1, count), rf::core::EStatus::Ok);
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(event.type, rf::platform::EEventType::Resize);
    EXPECT_EQ(event.width, 20u);
    EXPECT_EQ(event.height, 10u);
    EXPECT_EQ(other.destroy(), rf::core::EStatus::Ok);
}

TEST(GlContext, checks_run_without_a_display)
{
    rf::platform::GlContext context;
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);

    rf::platform::GlContextDesc desc = context_desc(3, 3, true, true);
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::Unsupported);

    desc = context_desc(4, 0, true, true);
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::Unsupported);

    desc = context_desc(5, 0, true, true);
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::Unsupported);

    desc = context_desc(4, 1, false, true);
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::Unsupported);

    desc = context_desc(4, 1, true, false);
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::InvalidArgument);

    desc = context_desc(4, 1, true, true);
    desc.offscreen_width = 0;
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::InvalidArgument);
    desc = context_desc(4, 1, true, true);
    desc.offscreen_height = 0;
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::InvalidArgument);
    desc = context_desc(4, 1, true, true);
    desc.offscreen_width = 65536;
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::InvalidArgument);

    desc = context_desc(4, 1, true, true);
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::Unsupported);
    desc = context_desc(4, 5, true, true);
    desc.debug = true;
    EXPECT_EQ(context.create(nullptr, desc), rf::core::EStatus::Unsupported);
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);

    rf::platform::Window window;
    desc = context_desc(4, 1, true, true);
    EXPECT_EQ(context.create(&window, desc), rf::core::EStatus::Unsupported);

    rf::platform::GlContext moved(std::move(context));
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(moved.destroy(), rf::core::EStatus::Ok);

    rf::platform::GlContext assigned;
    assigned = std::move(moved);
    EXPECT_EQ(moved.make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(assigned.destroy(), rf::core::EStatus::Ok);
}
