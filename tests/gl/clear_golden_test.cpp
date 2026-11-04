#include "generated/gl_functions.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <rf/core/EStatus.hpp>
#include <rf/core/build_commands.hpp>
#include <rf/core/build_desc.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/gl/gl_device.hpp>
#include <rf/gl/gl_device_desc.hpp>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>
#include <vector>

namespace
{
    constexpr rf::gl::GLenum k_no_error = 0;
    constexpr rf::gl::GLenum k_invalid_enum = 0x0500;
    constexpr rf::gl::GLenum k_rgba = 0x1908;
    constexpr rf::gl::GLenum k_unsigned_byte = 0x1401;
    constexpr rf::gl::GLenum k_pack_alignment = 0x0D05;
    constexpr rf::gl::GLenum k_scissor_test = 0x0C11;
    constexpr rf::gl::GLenum k_dither = 0x0BD0;
    constexpr rf::gl::GLenum k_framebuffer_srgb = 0x8DB9;
    constexpr rf::gl::GLenum k_color_writemask = 0x0C23;
    constexpr rf::gl::GLenum k_draw_buffer = 0x0C01;
    constexpr rf::gl::GLenum k_draw_framebuffer = 0x8CA9;
    constexpr rf::gl::GLenum k_attachment_red_size = 0x8212;
    constexpr rf::gl::GLenum k_attachment_green_size = 0x8213;
    constexpr rf::gl::GLenum k_attachment_blue_size = 0x8214;
    constexpr rf::gl::GLenum k_attachment_alpha_size = 0x8215;
    constexpr rf::gl::GLenum k_framebuffer = 0x8D40;
    constexpr rf::gl::GLenum k_color_attachment0 = 0x8CE0;
    constexpr rf::gl::GLenum k_framebuffer_complete = 0x8CD5;
    constexpr rf::gl::GLenum k_texture_2d = 0x0DE1;
    constexpr rf::gl::GLenum k_rgba8 = 0x8058;
    constexpr rf::gl::GLenum k_texture_min_filter = 0x2801;
    constexpr rf::gl::GLenum k_texture_mag_filter = 0x2800;
    constexpr rf::gl::GLenum k_nearest = 0x2600;
    constexpr rf::gl::GLenum k_renderer = 0x1F01;

    constexpr float k_clear_r = 0.0f;
    constexpr float k_clear_g = 0.25f;
    constexpr float k_clear_b = 0.5f;
    constexpr float k_clear_a = 1.0f;
    constexpr char k_golden_path[] = RF_SOURCE_DIR "/tests/gl/golden/clear_4x4.rgba";

    bool display_is_set()
    {
#if defined(_WIN32)
        return true;
#else
        const char* display = std::getenv("DISPLAY");
        return display != nullptr && display[0] != '\0';
#endif
    }

    void request_software_renderer()
    {
#if !defined(_WIN32)
        setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
#endif
    }

    std::uint8_t unorm8(float value)
    {
        if (!(value > 0.0f))
        {
            return 0;
        }

        if (value >= 1.0f)
        {
            return 255;
        }

        const float scaled = value * 255.0f;
        const int truncated = static_cast<int>(scaled);
        const float fraction = scaled - static_cast<float>(truncated);

        if (fraction > 0.5f)
        {
            return static_cast<std::uint8_t>(truncated + 1);
        }

        if (fraction < 0.5f)
        {
            return static_cast<std::uint8_t>(truncated);
        }

        if ((truncated & 1) == 0)
        {
            return static_cast<std::uint8_t>(truncated);
        }

        return static_cast<std::uint8_t>(truncated + 1);
    }

    bool load_golden(std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& pixels)
    {
        std::ifstream in(k_golden_path);

        if (!in)
        {
            return false;
        }

        if (!(in >> width >> height) || width == 0 || height == 0)
        {
            return false;
        }

        const std::uint64_t texels =
            static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);

        if (texels > 256)
        {
            return false;
        }

        pixels.resize(static_cast<std::size_t>(texels * 4));

        for (std::size_t index = 0; index < pixels.size(); ++index)
        {
            int value = -1;

            if (!(in >> value) || value < 0 || value > 255)
            {
                return false;
            }

            pixels[index] = static_cast<std::uint8_t>(value);
        }

        int extra = 0;
        return !(in >> extra);
    }

    rf::core::CommandStream clear_stream(float red, float green, float blue, float alpha)
    {
        rf::core::CommandStream stream{};
        stream.clear_r = red;
        stream.clear_g = green;
        stream.clear_b = blue;
        stream.clear_a = alpha;
        return stream;
    }

    rf::gl::GlDeviceDesc device_desc()
    {
        rf::gl::GlDeviceDesc desc{};
        desc.frames_in_flight = 2;
        desc.instance_capacity = 0;
        desc.texture_capacity = 1;
        desc.buffer_capacity = 1;
        desc.pipeline_capacity = 1;
        return desc;
    }

    bool channel_off(std::uint8_t got, std::uint8_t want, int tolerance)
    {
        const int delta = got > want ? static_cast<int>(got - want) : static_cast<int>(want - got);
        EXPECT_LE(delta, tolerance);
        return delta > tolerance;
    }

    // tolerance is per channel. A .5 unorm boundary may round either way, so
    // those channels pass 1. Clamps and exact k/255 values pass 0.
    void expect_solid(const std::vector<std::uint8_t>& pixels,
                      std::uint8_t red,
                      std::uint8_t green,
                      std::uint8_t blue,
                      std::uint8_t alpha,
                      int red_tolerance = 0,
                      int green_tolerance = 0,
                      int blue_tolerance = 0,
                      int alpha_tolerance = 0)
    {
        if (pixels.size() % 4 != 0)
        {
            ADD_FAILURE() << "pixel byte count";
            return;
        }

        for (std::size_t index = 0; index < pixels.size(); index += 4)
        {
            const bool red_off = channel_off(pixels[index], red, red_tolerance);
            const bool green_off = channel_off(pixels[index + 1], green, green_tolerance);
            const bool blue_off = channel_off(pixels[index + 2], blue, blue_tolerance);
            const bool alpha_off = channel_off(pixels[index + 3], alpha, alpha_tolerance);

            if (red_off || green_off || blue_off || alpha_off)
            {
                return;
            }
        }
    }

    struct PointerGuard
    {
        rf::gl::PFNGLCLEARPROC* slot = nullptr;
        rf::gl::PFNGLCLEARPROC saved = nullptr;

        explicit PointerGuard(rf::gl::PFNGLCLEARPROC* slot_in)
            : slot(slot_in),
              saved(*slot_in)
        {
        }

        ~PointerGuard()
        {
            *slot = saved;
        }

        PointerGuard(const PointerGuard&) = delete;
        PointerGuard& operator=(const PointerGuard&) = delete;
    };

    struct ColorTarget
    {
        rf::gl::GLuint fbo = 0;
        rf::gl::GLuint texture = 0;

        bool bind(std::uint32_t width, std::uint32_t height)
        {
            rf::gl::glGenTextures(1, &texture);
            rf::gl::glBindTexture(k_texture_2d, texture);
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_min_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_mag_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexImage2D(k_texture_2d,
                                 0,
                                 static_cast<rf::gl::GLint>(k_rgba8),
                                 static_cast<rf::gl::GLsizei>(width),
                                 static_cast<rf::gl::GLsizei>(height),
                                 0,
                                 k_rgba,
                                 k_unsigned_byte,
                                 nullptr);
            rf::gl::glGenFramebuffers(1, &fbo);
            rf::gl::glBindFramebuffer(k_framebuffer, fbo);
            rf::gl::glFramebufferTexture2D(k_framebuffer,
                                           k_color_attachment0,
                                           k_texture_2d,
                                           texture,
                                           0);
            const rf::gl::GLenum status = rf::gl::glCheckFramebufferStatus(k_framebuffer);
            return fbo != 0 && texture != 0 && status == k_framebuffer_complete &&
                   rf::gl::glGetError() == k_no_error;
        }

        ~ColorTarget()
        {
            if (rf::gl::glBindFramebuffer != nullptr)
            {
                rf::gl::glBindFramebuffer(k_framebuffer, 0);
            }

            if (fbo != 0 && rf::gl::glDeleteFramebuffers != nullptr)
            {
                rf::gl::glDeleteFramebuffers(1, &fbo);
            }

            if (texture != 0 && rf::gl::glDeleteTextures != nullptr)
            {
                rf::gl::glDeleteTextures(1, &texture);
            }

            if (rf::gl::glGetError == nullptr)
            {
                return;
            }

            while (rf::gl::glGetError() != k_no_error)
            {
            }
        }

        ColorTarget() = default;
        ColorTarget(const ColorTarget&) = delete;
        ColorTarget& operator=(const ColorTarget&) = delete;
    };
} // namespace

TEST(ClearSubmit, uninit_is_checked_before_the_stream)
{
    rf::gl::GlDevice device;
    rf::core::CommandStream stream = clear_stream(0.0f, 0.0f, 0.0f, 1.0f);
    stream.draw_count = 1;
    stream.clear_r = std::numeric_limits<float>::quiet_NaN();
    stream.draws = reinterpret_cast<rf::core::DrawSpritesCommand*>(static_cast<std::uintptr_t>(1));
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::InvalidArgument);
}

TEST(ClearSubmit, non_finite_clear_is_invalid_argument)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc()), rf::core::EStatus::Ok);
    const float channels[4] = {0.0f, 0.25f, 0.5f, 1.0f};
    const float bad[3] = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
    };

    for (int channel = 0; channel < 4; ++channel)
    {
        for (const float value : bad)
        {
            float rgba[4] = {channels[0], channels[1], channels[2], channels[3]};
            rgba[channel] = value;
            rf::core::CommandStream stream = clear_stream(rgba[0], rgba[1], rgba[2], rgba[3]);
            stream.draw_count = 4;
            stream.draws =
                reinterpret_cast<rf::core::DrawSpritesCommand*>(static_cast<std::uintptr_t>(1));
            EXPECT_EQ(device.submit(stream), rf::core::EStatus::InvalidArgument);
        }
    }
}

TEST(ClearSubmit, draw_with_zero_viewport_does_not_read_the_draw_list)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc()), rf::core::EStatus::Ok);
    rf::core::CommandStream one = clear_stream(k_clear_r, k_clear_g, k_clear_b, k_clear_a);
    one.draw_count = 1;
    one.draws = reinterpret_cast<rf::core::DrawSpritesCommand*>(static_cast<std::uintptr_t>(1));
    one.instances = reinterpret_cast<rf::core::GpuSpriteInstance*>(static_cast<std::uintptr_t>(1));
    EXPECT_EQ(device.submit(one), rf::core::EStatus::InvalidArgument);

    rf::core::CommandStream many = one;
    many.draw_count = 1000;
    EXPECT_EQ(device.submit(many), rf::core::EStatus::InvalidArgument);

    rf::core::CommandStream full = one;
    full.draw_count = std::numeric_limits<std::uint32_t>::max();
    EXPECT_EQ(device.submit(full), rf::core::EStatus::InvalidArgument);
}

TEST(ClearSubmit, null_clear_proc_is_backend_failure)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc()), rf::core::EStatus::Ok);
    PointerGuard guard(&rf::gl::glClear);
    rf::gl::glClear = nullptr;
    const rf::core::CommandStream stream = clear_stream(k_clear_r, k_clear_g, k_clear_b, k_clear_a);
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::BackendFailure);
}

TEST(ClearGolden, file_matches_the_unorm_formula)
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(load_golden(width, height, pixels));
    ASSERT_EQ(width, 4u);
    ASSERT_EQ(height, 4u);
    ASSERT_EQ(pixels.size(), 64u);
    EXPECT_EQ(unorm8(k_clear_r), 0);
    EXPECT_EQ(unorm8(k_clear_g), 64);
    EXPECT_EQ(unorm8(k_clear_b), 128);
    EXPECT_EQ(unorm8(k_clear_a), 255);
    EXPECT_EQ(unorm8(-0.0f), 0);
    EXPECT_EQ(unorm8(2.0f), 255);
    EXPECT_EQ(unorm8(-0.25f), 0);
    EXPECT_EQ(unorm8(2.5f / 255.0f), 2);
    EXPECT_EQ(unorm8(3.5f / 255.0f), 4);
    expect_solid(pixels,
                 unorm8(k_clear_r),
                 unorm8(k_clear_g),
                 unorm8(k_clear_b),
                 unorm8(k_clear_a));
}

class ClearGpu : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!display_is_set())
        {
            GTEST_SKIP() << "DISPLAY is unset";
        }

        request_software_renderer();
        rf::platform::GlContextDesc desc{};
        desc.major = 4;
        desc.minor = 1;
        desc.core_profile = true;
        desc.debug = false;
        desc.offscreen = true;
        desc.offscreen_width = 4;
        desc.offscreen_height = 4;
        const rf::core::EStatus created = context_.create(nullptr, desc);

        if (created == rf::core::EStatus::BackendFailure)
        {
            GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
        }

        ASSERT_EQ(created, rf::core::EStatus::Ok);
        ASSERT_EQ(context_.make_current(), rf::core::EStatus::Ok);
        ASSERT_EQ(rf::gl::load_functions(), rf::core::EStatus::Ok);

#if !defined(_WIN32)
        const char* software = std::getenv("LIBGL_ALWAYS_SOFTWARE");

        if (software != nullptr && software[0] == '1')
        {
            const auto* renderer = reinterpret_cast<const char*>(rf::gl::glGetString(k_renderer));
            ASSERT_NE(renderer, nullptr);
            EXPECT_NE(std::strstr(renderer, "llvmpipe"), nullptr) << renderer;
        }

#endif
        ASSERT_EQ(device_.init(device_desc()), rf::core::EStatus::Ok);
    }

    void TearDown() override
    {
        context_.destroy();
    }

    bool read_pixels(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t>& pixels)
    {
        pixels.assign(static_cast<std::size_t>(width) * height * 4, 0);
        rf::gl::GLint alignment = 4;
        rf::gl::glGetIntegerv(k_pack_alignment, &alignment);
        rf::gl::glPixelStorei(k_pack_alignment, 1);
        rf::gl::glReadPixels(0,
                             0,
                             static_cast<rf::gl::GLsizei>(width),
                             static_cast<rf::gl::GLsizei>(height),
                             k_rgba,
                             k_unsigned_byte,
                             pixels.data());
        rf::gl::glPixelStorei(k_pack_alignment, alignment);
        return rf::gl::glGetError() == k_no_error;
    }

    rf::platform::GlContext context_;
    rf::gl::GlDevice device_;
};

TEST_F(ClearGpu, offscreen_target_matches_the_golden)
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> golden;
    ASSERT_TRUE(load_golden(width, height, golden));
    ASSERT_EQ(width, 4u);
    ASSERT_EQ(height, 4u);

    ColorTarget target;
    ASSERT_TRUE(target.bind(width, height));
    rf::core::RenderScene scene{};
    scene.camera.half_extent_y = 1.0f;
    scene.camera.aspect = 1.0f;
    scene.camera.viewport_width = width;
    scene.camera.viewport_height = height;
    scene.camera.clear_r = k_clear_r;
    scene.camera.clear_g = k_clear_g;
    scene.camera.clear_b = k_clear_b;
    scene.camera.clear_a = k_clear_a;
    rf::core::BuildDesc desc{};
    desc.thread_count = 1;
    rf::core::CommandStream stream{};
    ASSERT_EQ(rf::core::build_commands(scene, desc, stream), rf::core::EStatus::Ok);
    stream.draws = reinterpret_cast<rf::core::DrawSpritesCommand*>(static_cast<std::uintptr_t>(1));
    stream.instances =
        reinterpret_cast<rf::core::GpuSpriteInstance*>(static_cast<std::uintptr_t>(1));
    stream.camera.clip[0] = std::numeric_limits<float>::quiet_NaN();
    stream.stats.sprite_count = 99;
    const rf::core::CommandStream before = stream;
    ASSERT_EQ(device_.submit(stream), rf::core::EStatus::Ok);
    EXPECT_EQ(std::memcmp(&before, &stream, sizeof(stream)), 0);
    EXPECT_EQ(before.command_hash(), stream.command_hash());
    EXPECT_EQ(rf::gl::glGetError(), k_no_error);

    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(width, height, pixels));
    EXPECT_EQ(pixels, golden);

    ASSERT_EQ(device_.submit(clear_stream(0.0f, 0.0f, 0.0f, 0.0f)), rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(width, height, pixels));
    expect_solid(pixels, 0, 0, 0, 0);
    ASSERT_EQ(device_.submit(clear_stream(k_clear_r, k_clear_g, k_clear_b, k_clear_a)),
              rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(width, height, pixels));
    EXPECT_EQ(pixels, golden);
}

TEST_F(ClearGpu, one_pixel_clamps_and_keeps_negative_zero)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    ASSERT_EQ(device_.submit(clear_stream(-0.0f, -0.0f, -0.0f, -0.0f)), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_solid(pixels, 0, 0, 0, 0);

    ASSERT_EQ(device_.submit(clear_stream(2.5f / 255.0f, -1.0f, 2.0f, -0.0f)),
              rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_solid(pixels, unorm8(2.5f / 255.0f), 0, 255, 0, 1, 0, 0, 0);

    ASSERT_EQ(device_.submit(clear_stream(3.5f / 255.0f, 0.5f, 0.0f, 1.0f)), rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_solid(pixels, unorm8(3.5f / 255.0f), unorm8(0.5f), 0, 255, 1, 1, 0, 0);
}

TEST_F(ClearGpu, default_framebuffer_zero_and_one_are_exact)
{
    ASSERT_EQ(device_.submit(clear_stream(0.0f, 0.0f, 0.0f, 0.0f)), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    expect_solid(pixels, 0, 0, 0, 0);

    ASSERT_EQ(device_.submit(clear_stream(1.0f, 1.0f, 1.0f, 1.0f)), rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    expect_solid(pixels, 255, 255, 255, 255);

    rf::gl::GLint draw = 0;
    rf::gl::GLint red = 0;
    rf::gl::GLint green = 0;
    rf::gl::GLint blue = 0;
    rf::gl::GLint alpha = 0;
    rf::gl::glGetIntegerv(k_draw_buffer, &draw);
    rf::gl::glGetFramebufferAttachmentParameteriv(k_draw_framebuffer,
                                                  static_cast<rf::gl::GLenum>(draw),
                                                  k_attachment_red_size,
                                                  &red);
    rf::gl::glGetFramebufferAttachmentParameteriv(k_draw_framebuffer,
                                                  static_cast<rf::gl::GLenum>(draw),
                                                  k_attachment_green_size,
                                                  &green);
    rf::gl::glGetFramebufferAttachmentParameteriv(k_draw_framebuffer,
                                                  static_cast<rf::gl::GLenum>(draw),
                                                  k_attachment_blue_size,
                                                  &blue);
    rf::gl::glGetFramebufferAttachmentParameteriv(k_draw_framebuffer,
                                                  static_cast<rf::gl::GLenum>(draw),
                                                  k_attachment_alpha_size,
                                                  &alpha);
    ASSERT_EQ(rf::gl::glGetError(), k_no_error);

    if (red == 8 && green == 8 && blue == 8 && alpha == 8)
    {
        ASSERT_EQ(device_.submit(clear_stream(k_clear_r, k_clear_g, k_clear_b, k_clear_a)),
                  rf::core::EStatus::Ok);
        ASSERT_TRUE(read_pixels(4, 4, pixels));
        expect_solid(pixels,
                     unorm8(k_clear_r),
                     unorm8(k_clear_g),
                     unorm8(k_clear_b),
                     unorm8(k_clear_a));
    }
}

TEST_F(ClearGpu, rejection_leaves_the_target_unchanged)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(4, 4));
    ASSERT_EQ(device_.submit(clear_stream(0.0f, 1.0f, 0.0f, 1.0f)), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    expect_solid(pixels, 0, 255, 0, 255);

    rf::core::CommandStream draws = clear_stream(1.0f, 0.0f, 0.0f, 1.0f);
    draws.draw_count = 1;
    draws.draws = reinterpret_cast<rf::core::DrawSpritesCommand*>(static_cast<std::uintptr_t>(1));
    EXPECT_EQ(device_.submit(draws), rf::core::EStatus::InvalidArgument);
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    expect_solid(pixels, 0, 255, 0, 255);

    EXPECT_EQ(
        device_.submit(clear_stream(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 1.0f)),
        rf::core::EStatus::InvalidArgument);
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    expect_solid(pixels, 0, 255, 0, 255);
    EXPECT_EQ(rf::gl::glGetError(), k_no_error);
}

TEST_F(ClearGpu, clear_state_is_restored_and_does_not_clip)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(4, 4));
    ASSERT_EQ(device_.submit(clear_stream(0.0f, 0.0f, 0.0f, 1.0f)), rf::core::EStatus::Ok);
    rf::gl::glEnable(k_scissor_test);
    rf::gl::glScissor(0, 0, 0, 0);
    rf::gl::glDisable(k_dither);
    rf::gl::glEnable(k_framebuffer_srgb);
    rf::gl::glColorMask(0, 0, 0, 0);
    ASSERT_EQ(rf::gl::glGetError(), k_no_error);

    ASSERT_EQ(device_.submit(clear_stream(1.0f, 0.0f, 0.0f, 1.0f)), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    expect_solid(pixels, 255, 0, 0, 255);
    EXPECT_EQ(rf::gl::glIsEnabled(k_scissor_test), 1);
    EXPECT_EQ(rf::gl::glIsEnabled(k_dither), 0);
    EXPECT_EQ(rf::gl::glIsEnabled(k_framebuffer_srgb), 1);
    rf::gl::GLboolean mask[4] = {};
    rf::gl::glGetBooleanv(k_color_writemask, mask);
    EXPECT_EQ(mask[0], 0);
    EXPECT_EQ(mask[1], 0);
    EXPECT_EQ(mask[2], 0);
    EXPECT_EQ(mask[3], 0);
    EXPECT_EQ(rf::gl::glGetError(), k_no_error);
}

TEST_F(ClearGpu, submit_leaves_an_open_fence_open)
{
    ASSERT_EQ(device_.begin_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device_.begin_frame(1), rf::core::EStatus::Ok);
    ASSERT_EQ(device_.submit(clear_stream(0.0f, 0.0f, 0.0f, 1.0f)), rf::core::EStatus::Ok);
    EXPECT_EQ(device_.begin_frame(2), rf::core::EStatus::OutOfCapacity);
    ASSERT_EQ(device_.end_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device_.begin_frame(2), rf::core::EStatus::Ok);
}

TEST_F(ClearGpu, null_proc_does_not_drain_a_sticky_error)
{
    rf::gl::glEnable(0);
    PointerGuard guard(&rf::gl::glClear);
    rf::gl::glClear = nullptr;
    EXPECT_EQ(device_.submit(clear_stream(1.0f, 1.0f, 1.0f, 1.0f)),
              rf::core::EStatus::BackendFailure);
    EXPECT_EQ(rf::gl::glGetError(), k_invalid_enum);
    EXPECT_EQ(rf::gl::glGetError(), k_no_error);
}
