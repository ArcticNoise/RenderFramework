#include "generated/gl_functions.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/EBufferUse.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/ETextureFormat.hpp>
#include <rf/core/buffer_desc.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/pipeline_desc.hpp>
#include <rf/core/texture_desc.hpp>
#include <rf/core/texture_upload.hpp>
#include <rf/gl/gl_device.hpp>
#include <rf/gl/gl_device_desc.hpp>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>
#include <type_traits>

static_assert(std::is_abstract_v<rf::core::Device>);
static_assert(!std::is_copy_constructible_v<rf::core::Device>);
static_assert(!std::is_copy_constructible_v<rf::gl::GlDevice>);
static_assert(std::is_trivially_copyable_v<rf::core::TextureDesc>);
static_assert(std::is_trivially_destructible_v<rf::core::TextureDesc>);
static_assert(std::is_trivially_copyable_v<rf::core::TextureUpload>);
static_assert(std::is_trivially_copyable_v<rf::core::BufferDesc>);
static_assert(std::is_trivially_copyable_v<rf::core::PipelineDesc>);
static_assert(std::is_trivially_copyable_v<rf::gl::GlDeviceDesc>);
static_assert(std::is_same_v<std::underlying_type_t<rf::core::ETextureFormat>, std::uint8_t>);
static_assert(std::is_same_v<std::underlying_type_t<rf::core::EBufferUse>, std::uint8_t>);
static_assert(static_cast<std::uint8_t>(rf::core::ETextureFormat::Rgba8Unorm) == 1);
static_assert(static_cast<std::uint8_t>(rf::core::ETextureFormat::Rgba8Srgb) == 2);
static_assert(static_cast<std::uint8_t>(rf::core::ETextureFormat::Rgba8Normal) == 3);
static_assert(static_cast<std::uint8_t>(rf::core::EBufferUse::Vertex) == 1);
static_assert(static_cast<std::uint8_t>(rf::core::EBufferUse::Index) == 2);
static_assert(static_cast<std::uint8_t>(rf::core::EBufferUse::Uniform) == 3);

namespace
{
    constexpr rf::gl::GLenum k_no_error = 0;
    constexpr rf::gl::GLenum k_rgba = 0x1908;
    constexpr rf::gl::GLenum k_unsigned_byte = 0x1401;
    constexpr rf::gl::GLenum k_texture_2d = 0x0DE1;
    constexpr rf::gl::GLenum k_max_texture_size = 0x0D33;
    constexpr rf::gl::GLenum k_array_buffer = 0x8892;
    constexpr rf::gl::GLenum k_element_array_buffer = 0x8893;
    constexpr rf::gl::GLenum k_uniform_buffer = 0x8A11;
    constexpr rf::gl::GLenum k_renderer = 0x1F01;
    constexpr rf::gl::GLboolean k_true = 1;
    constexpr rf::gl::GLboolean k_false = 0;

    constexpr rf::core::TextureHandle k_sentinel_texture{7, 9};
    constexpr rf::core::BufferHandle k_sentinel_buffer{3, 4};
    constexpr rf::core::PipelineHandle k_sentinel_pipeline{5, 6};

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

    rf::platform::GlContextDesc offscreen_desc()
    {
        rf::platform::GlContextDesc desc{};
        desc.major = 4;
        desc.minor = 1;
        desc.core_profile = true;
        desc.debug = false;
        desc.offscreen = true;
        desc.offscreen_width = 64;
        desc.offscreen_height = 64;
        return desc;
    }

    rf::gl::GlDeviceDesc device_desc(std::uint32_t textures,
                                     std::uint32_t buffers,
                                     std::uint32_t pipelines)
    {
        rf::gl::GlDeviceDesc desc{};
        desc.frames_in_flight = 2;
        desc.instance_capacity = 0;
        desc.texture_capacity = textures;
        desc.buffer_capacity = buffers;
        desc.pipeline_capacity = pipelines;
        return desc;
    }

    rf::core::TextureDesc texture_desc(std::uint32_t width,
                                       std::uint32_t height,
                                       rf::core::ETextureFormat format)
    {
        rf::core::TextureDesc desc{};
        desc.width = width;
        desc.height = height;
        desc.format = format;
        return desc;
    }

    rf::core::BufferDesc buffer_desc(std::uint32_t size, rf::core::EBufferUse use)
    {
        rf::core::BufferDesc desc{};
        desc.size_bytes = size;
        desc.use = use;
        return desc;
    }

    void expect_clean()
    {
        if (rf::gl::glGetError == nullptr)
        {
            ADD_FAILURE() << "glGetError is null";
            return;
        }

        EXPECT_EQ(rf::gl::glGetError(), k_no_error);
    }

    struct PointerGuard
    {
        rf::gl::PFNGLGENTEXTURESPROC* slot = nullptr;
        rf::gl::PFNGLGENTEXTURESPROC saved = nullptr;

        explicit PointerGuard(rf::gl::PFNGLGENTEXTURESPROC* slot_in)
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

    struct ShaderCounters
    {
        int shaders_created = 0;
        int shaders_deleted = 0;
        int programs_created = 0;
        int programs_deleted = 0;
        rf::gl::PFNGLCREATESHADERPROC create_shader = nullptr;
        rf::gl::PFNGLDELETESHADERPROC delete_shader = nullptr;
        rf::gl::PFNGLCREATEPROGRAMPROC create_program = nullptr;
        rf::gl::PFNGLDELETEPROGRAMPROC delete_program = nullptr;
    };

    ShaderCounters* g_counters = nullptr;

    rf::gl::GLuint counting_create_shader(rf::gl::GLenum type)
    {
        ++g_counters->shaders_created;
        return g_counters->create_shader(type);
    }

    void counting_delete_shader(rf::gl::GLuint shader)
    {
        ++g_counters->shaders_deleted;
        g_counters->delete_shader(shader);
    }

    rf::gl::GLuint counting_create_program()
    {
        ++g_counters->programs_created;
        return g_counters->create_program();
    }

    void counting_delete_program(rf::gl::GLuint program)
    {
        ++g_counters->programs_deleted;
        g_counters->delete_program(program);
    }

    struct CounterGuard
    {
        ShaderCounters counters{};

        CounterGuard()
        {
            counters.create_shader = rf::gl::glCreateShader;
            counters.delete_shader = rf::gl::glDeleteShader;
            counters.create_program = rf::gl::glCreateProgram;
            counters.delete_program = rf::gl::glDeleteProgram;
            g_counters = &counters;
            rf::gl::glCreateShader = &counting_create_shader;
            rf::gl::glDeleteShader = &counting_delete_shader;
            rf::gl::glCreateProgram = &counting_create_program;
            rf::gl::glDeleteProgram = &counting_delete_program;
        }

        ~CounterGuard()
        {
            rf::gl::glCreateShader = counters.create_shader;
            rf::gl::glDeleteShader = counters.delete_shader;
            rf::gl::glCreateProgram = counters.create_program;
            rf::gl::glDeleteProgram = counters.delete_program;
            g_counters = nullptr;
        }

        CounterGuard(const CounterGuard&) = delete;
        CounterGuard& operator=(const CounterGuard&) = delete;
    };
} // namespace

TEST(GlDevice, uninit_rejects_use_and_a_null_draw_list_is_invalid)
{
    rf::gl::GlDevice device;
    EXPECT_EQ(device.frame_ring().resolve(k_sentinel_texture), rf::core::EStatus::InvalidArgument);

    rf::core::TextureHandle texture = k_sentinel_texture;
    EXPECT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), texture),
        rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(texture, k_sentinel_texture);
    EXPECT_EQ(device.destroy_texture(k_sentinel_texture), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.upload_texture(k_sentinel_texture, rf::core::TextureUpload{}),
              rf::core::EStatus::InvalidArgument);

    rf::core::BufferHandle buffer = k_sentinel_buffer;
    EXPECT_EQ(device.create_buffer(buffer_desc(4, rf::core::EBufferUse::Vertex), buffer),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(buffer, k_sentinel_buffer);
    EXPECT_EQ(device.destroy_buffer(k_sentinel_buffer), rf::core::EStatus::InvalidArgument);
    const std::uint8_t byte = 1;
    EXPECT_EQ(device.write_buffer(k_sentinel_buffer, 0, &byte, 1),
              rf::core::EStatus::InvalidArgument);

    rf::core::PipelineHandle pipeline = k_sentinel_pipeline;
    rf::core::PipelineDesc pipeline_desc{};
    pipeline_desc.blend = rf::core::EBlendMode::Opaque;
    EXPECT_EQ(device.create_pipeline(pipeline_desc, pipeline), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pipeline, k_sentinel_pipeline);
    EXPECT_EQ(device.create_pipeline(pipeline_desc, "v", "f", pipeline),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pipeline, k_sentinel_pipeline);
    EXPECT_EQ(device.destroy_pipeline(k_sentinel_pipeline), rf::core::EStatus::InvalidArgument);

    std::uint32_t name = 11;
    EXPECT_EQ(device.texture_name(k_sentinel_texture, name), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(name, 11u);
    EXPECT_EQ(device.buffer_name(k_sentinel_buffer, name), rf::core::EStatus::InvalidArgument);
    rf::core::EBlendMode blend = rf::core::EBlendMode::Alpha;
    EXPECT_EQ(device.pipeline_blend(k_sentinel_pipeline, blend),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(blend, rf::core::EBlendMode::Alpha);

    EXPECT_EQ(device.begin_frame(0), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.end_frame(0), rf::core::EStatus::InvalidArgument);
    rf::core::CommandStream pending{};
    pending.draw_count = 1;
    pending.clear_r = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(device.submit(pending), rf::core::EStatus::InvalidArgument);

    ASSERT_EQ(device.init(device_desc(1, 1, 1)), rf::core::EStatus::Ok);
    pending.clear_r = 0.0f;
    EXPECT_EQ(device.submit(pending), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.init(device_desc(1, 1, 1)), rf::core::EStatus::InvalidArgument);
}

TEST(GlDevice, init_rejects_bad_frame_desc)
{
    rf::gl::GlDevice device;
    rf::gl::GlDeviceDesc desc = device_desc(1, 1, 1);
    desc.frames_in_flight = 0;
    EXPECT_EQ(device.init(desc), rf::core::EStatus::InvalidArgument);

    desc.frames_in_flight = 5;
    EXPECT_EQ(device.init(desc), rf::core::EStatus::InvalidArgument);

    desc.frames_in_flight = 3;
    desc.instance_capacity = std::numeric_limits<std::uint32_t>::max() / 2 + 1;
    EXPECT_EQ(device.init(desc), rf::core::EStatus::InvalidArgument);

    desc.frames_in_flight = 2;
    desc.instance_capacity = 0;
    ASSERT_EQ(device.init(desc), rf::core::EStatus::Ok);
    EXPECT_EQ(device.frame_ring().resolve(k_sentinel_texture), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.begin_frame(1), rf::core::EStatus::InvalidArgument);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device.end_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
}

TEST(GlDevice, bad_desc_and_empty_capacity_leave_handles)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(0, 0, 0)), rf::core::EStatus::Ok);

    rf::core::TextureHandle texture = k_sentinel_texture;
    EXPECT_EQ(
        device.create_texture(texture_desc(0, 1, rf::core::ETextureFormat::Rgba8Unorm), texture),
        rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(texture, k_sentinel_texture);
    EXPECT_EQ(
        device.create_texture(texture_desc(1, 0, rf::core::ETextureFormat::Rgba8Unorm), texture),
        rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.create_texture(texture_desc(1, 1, static_cast<rf::core::ETextureFormat>(0)),
                                    texture),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.create_texture(texture_desc(1, 1, static_cast<rf::core::ETextureFormat>(4)),
                                    texture),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), texture),
        rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(texture, k_sentinel_texture);

    rf::core::BufferHandle buffer = k_sentinel_buffer;
    EXPECT_EQ(device.create_buffer(buffer_desc(0, rf::core::EBufferUse::Vertex), buffer),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(buffer, k_sentinel_buffer);
    EXPECT_EQ(device.create_buffer(buffer_desc(4, static_cast<rf::core::EBufferUse>(0)), buffer),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.create_buffer(buffer_desc(4, rf::core::EBufferUse::Index), buffer),
              rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(buffer, k_sentinel_buffer);

    rf::core::PipelineHandle pipeline = k_sentinel_pipeline;
    rf::core::PipelineDesc bad{};
    EXPECT_EQ(device.create_pipeline(bad, pipeline), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pipeline, k_sentinel_pipeline);
    rf::core::PipelineDesc opaque{};
    opaque.blend = rf::core::EBlendMode::Opaque;
    EXPECT_EQ(device.create_pipeline(opaque, nullptr, "fragment", pipeline),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(device.create_pipeline(opaque, "vertex", nullptr, pipeline),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pipeline, k_sentinel_pipeline);
    EXPECT_EQ(device.create_pipeline(opaque, pipeline), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(pipeline, k_sentinel_pipeline);

    EXPECT_EQ(device.destroy_texture(rf::core::TextureHandle{}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.destroy_buffer(rf::core::BufferHandle{}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.destroy_pipeline(rf::core::PipelineHandle{}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.destroy_texture(rf::core::TextureHandle{0, 1}),
              rf::core::EStatus::StaleHandle);
}

TEST(GlDevice, null_texture_proc_is_backend_failure)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(1, 1, 1)), rf::core::EStatus::Ok);
    PointerGuard guard(&rf::gl::glGenTextures);
    rf::gl::glGenTextures = nullptr;
    rf::core::TextureHandle texture = k_sentinel_texture;
    EXPECT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), texture),
        rf::core::EStatus::BackendFailure);
    EXPECT_EQ(texture, k_sentinel_texture);
}

class GlDeviceGpu : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!display_is_set())
        {
            GTEST_SKIP() << "DISPLAY is unset";
        }

        request_software_renderer();
        const rf::core::EStatus created = context_.create(nullptr, offscreen_desc());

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
    }

    void TearDown() override
    {
        context_.destroy();
    }

    rf::platform::GlContext context_;
};

TEST_F(GlDeviceGpu, texture_create_upload_destroy_and_second_destroy)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(4, 1, 1)), rf::core::EStatus::Ok);

    rf::core::TextureHandle handle{};
    ASSERT_EQ(
        device.create_texture(texture_desc(2, 2, rf::core::ETextureFormat::Rgba8Unorm), handle),
        rf::core::EStatus::Ok);
    EXPECT_EQ(handle.generation, 1u);
    expect_clean();

    std::uint32_t name = 0;
    ASSERT_EQ(device.texture_name(handle, name), rf::core::EStatus::Ok);
    EXPECT_NE(name, 0u);
    EXPECT_EQ(rf::gl::glIsTexture(name), k_true);

    const std::uint8_t pixels[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    rf::core::TextureUpload upload{};
    upload.pixels = pixels;
    upload.width = 2;
    upload.height = 2;
    upload.stride_bytes = 8;
    ASSERT_EQ(device.upload_texture(handle, upload), rf::core::EStatus::Ok);
    expect_clean();

    std::uint8_t readback[16] = {};
    rf::gl::glBindTexture(k_texture_2d, name);
    rf::gl::glGetTexImage(k_texture_2d, 0, k_rgba, k_unsigned_byte, readback);
    rf::gl::glBindTexture(k_texture_2d, 0);
    EXPECT_EQ(std::memcmp(readback, pixels, sizeof(pixels)), 0);
    expect_clean();

    rf::core::TextureUpload bad = upload;
    bad.pixels = nullptr;
    EXPECT_EQ(device.upload_texture(handle, bad), rf::core::EStatus::InvalidArgument);
    bad = upload;
    bad.width = 1;
    EXPECT_EQ(device.upload_texture(handle, bad), rf::core::EStatus::InvalidArgument);
    bad = upload;
    bad.stride_bytes = 4;
    EXPECT_EQ(device.upload_texture(handle, bad), rf::core::EStatus::InvalidArgument);
    bad = upload;
    bad.stride_bytes = 9;
    EXPECT_EQ(device.upload_texture(handle, bad), rf::core::EStatus::InvalidArgument);
    rf::gl::glBindTexture(k_texture_2d, name);
    rf::gl::glGetTexImage(k_texture_2d, 0, k_rgba, k_unsigned_byte, readback);
    rf::gl::glBindTexture(k_texture_2d, 0);
    EXPECT_EQ(std::memcmp(readback, pixels, sizeof(pixels)), 0);

    const std::uint8_t padded[24] = {8, 7, 6, 5, 4, 3, 2, 1, 0, 0, 0, 0,
                                     1, 1, 1, 1, 2, 2, 2, 2, 9, 9, 9, 9};
    rf::core::TextureUpload wide = upload;
    wide.pixels = padded;
    wide.stride_bytes = 12;
    ASSERT_EQ(device.upload_texture(handle, wide), rf::core::EStatus::Ok);
    expect_clean();
    const std::uint8_t expect_wide[16] = {8, 7, 6, 5, 4, 3, 2, 1, 1, 1, 1, 1, 2, 2, 2, 2};
    rf::gl::glBindTexture(k_texture_2d, name);
    rf::gl::glGetTexImage(k_texture_2d, 0, k_rgba, k_unsigned_byte, readback);
    rf::gl::glBindTexture(k_texture_2d, 0);
    EXPECT_EQ(std::memcmp(readback, expect_wide, sizeof(expect_wide)), 0);

    ASSERT_EQ(device.destroy_texture(handle), rf::core::EStatus::Ok);
    expect_clean();
    EXPECT_EQ(rf::gl::glIsTexture(name), k_false);
    EXPECT_EQ(device.destroy_texture(handle), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.upload_texture(handle, upload), rf::core::EStatus::StaleHandle);
    std::uint32_t stale_name = 4;
    EXPECT_EQ(device.texture_name(handle, stale_name), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(stale_name, 4u);
    EXPECT_EQ(device.frame_ring().resolve(handle), rf::core::EStatus::StaleHandle);

    rf::core::TextureHandle again{};
    ASSERT_EQ(device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Srgb), again),
              rf::core::EStatus::Ok);
    EXPECT_EQ(again.index, handle.index);
    EXPECT_EQ(again.generation, 2u);
    expect_clean();
    ASSERT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Normal), handle),
        rf::core::EStatus::Ok);
    expect_clean();

    rf::gl::GLint max_size = 0;
    rf::gl::glGetIntegerv(k_max_texture_size, &max_size);
    ASSERT_GT(max_size, 0);
    rf::core::TextureHandle too_big = k_sentinel_texture;
    EXPECT_EQ(device.create_texture(texture_desc(static_cast<std::uint32_t>(max_size) + 1,
                                                 1,
                                                 rf::core::ETextureFormat::Rgba8Unorm),
                                    too_big),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(too_big, k_sentinel_texture);
    expect_clean();
}

TEST_F(GlDeviceGpu, texture_table_fills_and_reuses_the_newest_index)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(2, 1, 1)), rf::core::EStatus::Ok);
    rf::core::TextureHandle first{};
    rf::core::TextureHandle second{};
    rf::core::TextureHandle third = k_sentinel_texture;
    ASSERT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), first),
        rf::core::EStatus::Ok);
    ASSERT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), second),
        rf::core::EStatus::Ok);
    EXPECT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), third),
        rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(third, k_sentinel_texture);
    ASSERT_EQ(device.destroy_texture(first), rf::core::EStatus::Ok);
    ASSERT_EQ(device.destroy_texture(second), rf::core::EStatus::Ok);
    rf::core::TextureHandle reused{};
    ASSERT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), reused),
        rf::core::EStatus::Ok);
    EXPECT_EQ(reused.index, second.index);
    EXPECT_EQ(reused.generation, 2u);
    expect_clean();
}

TEST_F(GlDeviceGpu, buffer_write_roundtrip_and_stale_handle)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(1, 3, 1)), rf::core::EStatus::Ok);

    const rf::core::EBufferUse uses[] = {
        rf::core::EBufferUse::Vertex,
        rf::core::EBufferUse::Index,
        rf::core::EBufferUse::Uniform,
    };
    const rf::gl::GLenum targets[] = {k_array_buffer, k_element_array_buffer, k_uniform_buffer};

    for (int i = 0; i < 3; ++i)
    {
        rf::core::BufferHandle handle{};
        ASSERT_EQ(device.create_buffer(buffer_desc(8, uses[i]), handle), rf::core::EStatus::Ok);
        expect_clean();
        std::uint32_t name = 0;
        ASSERT_EQ(device.buffer_name(handle, name), rf::core::EStatus::Ok);
        EXPECT_EQ(rf::gl::glIsBuffer(name), k_true);

        const std::uint8_t initial[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        ASSERT_EQ(device.write_buffer(handle, 0, initial, 8), rf::core::EStatus::Ok);
        expect_clean();
        const std::uint8_t mid[4] = {9, 9, 9, 9};
        ASSERT_EQ(device.write_buffer(handle, 2, mid, 4), rf::core::EStatus::Ok);
        expect_clean();
        ASSERT_EQ(device.write_buffer(handle, 8, nullptr, 0), rf::core::EStatus::Ok);
        EXPECT_EQ(device.write_buffer(handle, 0, nullptr, 4), rf::core::EStatus::InvalidArgument);
        EXPECT_EQ(device.write_buffer(handle, 6, initial, 4), rf::core::EStatus::InvalidArgument);
        EXPECT_EQ(
            device.write_buffer(handle, std::numeric_limits<std::uint32_t>::max(), initial, 1),
            rf::core::EStatus::InvalidArgument);

        std::uint8_t readback[8] = {};
        rf::gl::glBindBuffer(targets[i], name);
        rf::gl::glGetBufferSubData(targets[i], 0, 8, readback);
        rf::gl::glBindBuffer(targets[i], 0);
        const std::uint8_t expect_bytes[8] = {1, 2, 9, 9, 9, 9, 7, 8};
        EXPECT_EQ(std::memcmp(readback, expect_bytes, sizeof(expect_bytes)), 0);
        expect_clean();

        ASSERT_EQ(device.destroy_buffer(handle), rf::core::EStatus::Ok);
        EXPECT_EQ(rf::gl::glIsBuffer(name), k_false);
        EXPECT_EQ(device.destroy_buffer(handle), rf::core::EStatus::StaleHandle);
        EXPECT_EQ(device.write_buffer(handle, 0, initial, 1), rf::core::EStatus::StaleHandle);
        expect_clean();
    }
}

TEST_F(GlDeviceGpu, pipelines_link_and_shader_failure_does_not_leak)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(1, 1, 1)), rf::core::EStatus::Ok);

    rf::core::PipelineDesc alpha{};
    alpha.blend = rf::core::EBlendMode::Alpha;
    const char* bad_vertex = "this is not glsl";
    const char* fragment = "#version 410 core\n"
                           "layout(location = 0) out vec4 color;\n"
                           "void main() { color = vec4(1.0); }\n";
    rf::core::PipelineHandle failed = k_sentinel_pipeline;

    {
        CounterGuard guard;
        EXPECT_EQ(device.create_pipeline(alpha, bad_vertex, fragment, failed),
                  rf::core::EStatus::BackendFailure);
        EXPECT_EQ(failed, k_sentinel_pipeline);
        EXPECT_EQ(guard.counters.shaders_created, guard.counters.shaders_deleted);
        EXPECT_GT(guard.counters.shaders_created, 0);
        EXPECT_EQ(guard.counters.programs_created, guard.counters.programs_deleted);
    }

    expect_clean();

    const char* vertex = "#version 410 core\n"
                         "out vec4 color;\n"
                         "void main() { gl_Position = vec4(0.0); color = vec4(1.0); }\n";
    const char* mismatch = "#version 410 core\n"
                           "in vec3 color;\n"
                           "layout(location = 0) out vec4 frag;\n"
                           "void main() { frag = vec4(color, 1.0); }\n";

    {
        CounterGuard guard;
        EXPECT_EQ(device.create_pipeline(alpha, vertex, mismatch, failed),
                  rf::core::EStatus::BackendFailure);
        EXPECT_EQ(failed, k_sentinel_pipeline);
        EXPECT_EQ(guard.counters.shaders_created, 2);
        EXPECT_EQ(guard.counters.shaders_deleted, 2);
        EXPECT_EQ(guard.counters.programs_created, 1);
        EXPECT_EQ(guard.counters.programs_deleted, 1);
    }

    expect_clean();

    rf::core::PipelineHandle first{};

    {
        CounterGuard guard;
        rf::core::PipelineDesc desc{};
        desc.blend = rf::core::EBlendMode::Opaque;
        ASSERT_EQ(device.create_pipeline(desc, first), rf::core::EStatus::Ok);
        EXPECT_EQ(guard.counters.shaders_created, 2);
        EXPECT_EQ(guard.counters.shaders_deleted, 2);
        EXPECT_EQ(guard.counters.programs_created, 1);
        EXPECT_EQ(guard.counters.programs_deleted, 0);
    }

    expect_clean();
    rf::core::EBlendMode stored = rf::core::EBlendMode::Alpha;
    ASSERT_EQ(device.pipeline_blend(first, stored), rf::core::EStatus::Ok);
    EXPECT_EQ(stored, rf::core::EBlendMode::Opaque);
    std::uint32_t name = 0;
    ASSERT_EQ(device.pipeline_name(first, name), rf::core::EStatus::Ok);
    EXPECT_EQ(rf::gl::glIsProgram(name), k_true);

    rf::core::PipelineHandle second = k_sentinel_pipeline;
    EXPECT_EQ(device.create_pipeline(alpha, second), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(second, k_sentinel_pipeline);

    {
        CounterGuard guard;
        EXPECT_EQ(device.create_pipeline(alpha, bad_vertex, fragment, failed),
                  rf::core::EStatus::OutOfCapacity);
        EXPECT_EQ(failed, k_sentinel_pipeline);
        EXPECT_EQ(guard.counters.shaders_created, 0);
        EXPECT_EQ(guard.counters.shaders_deleted, 0);
        EXPECT_EQ(guard.counters.programs_created, 0);
    }

    ASSERT_EQ(device.destroy_pipeline(first), rf::core::EStatus::Ok);
    EXPECT_EQ(rf::gl::glIsProgram(name), k_false);
    EXPECT_EQ(device.destroy_pipeline(first), rf::core::EStatus::StaleHandle);
    stored = rf::core::EBlendMode::Premultiplied;
    EXPECT_EQ(device.pipeline_blend(first, stored), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(stored, rf::core::EBlendMode::Premultiplied);
    expect_clean();

    rf::core::PipelineDesc premultiplied{};
    premultiplied.blend = rf::core::EBlendMode::Premultiplied;
    ASSERT_EQ(device.create_pipeline(premultiplied, second), rf::core::EStatus::Ok);
    ASSERT_EQ(device.pipeline_blend(second, stored), rf::core::EStatus::Ok);
    EXPECT_EQ(stored, rf::core::EBlendMode::Premultiplied);
    EXPECT_EQ(second.index, first.index);
    EXPECT_EQ(second.generation, 2u);
    expect_clean();
}

TEST_F(GlDeviceGpu, destroy_during_a_frame_stays_live_until_the_newest_fence)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc(4, 2, 2)), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(1), rf::core::EStatus::Ok);

    rf::core::TextureHandle texture{};
    ASSERT_EQ(
        device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), texture),
        rf::core::EStatus::Ok);
    std::uint32_t texture_name = 0;
    ASSERT_EQ(device.texture_name(texture, texture_name), rf::core::EStatus::Ok);

    rf::core::BufferHandle buffer{};
    ASSERT_EQ(device.create_buffer(buffer_desc(4, rf::core::EBufferUse::Vertex), buffer),
              rf::core::EStatus::Ok);
    std::uint32_t buffer_name = 0;
    ASSERT_EQ(device.buffer_name(buffer, buffer_name), rf::core::EStatus::Ok);

    rf::core::PipelineDesc opaque{};
    opaque.blend = rf::core::EBlendMode::Opaque;
    rf::core::PipelineHandle pipeline{};
    ASSERT_EQ(device.create_pipeline(opaque, pipeline), rf::core::EStatus::Ok);
    std::uint32_t pipeline_name = 0;
    ASSERT_EQ(device.pipeline_name(pipeline, pipeline_name), rf::core::EStatus::Ok);

    ASSERT_EQ(device.destroy_texture(texture), rf::core::EStatus::Ok);
    ASSERT_EQ(device.destroy_buffer(buffer), rf::core::EStatus::Ok);
    ASSERT_EQ(device.destroy_pipeline(pipeline), rf::core::EStatus::Ok);
    EXPECT_EQ(device.destroy_texture(texture), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.upload_texture(texture, rf::core::TextureUpload{}),
              rf::core::EStatus::StaleHandle);
    EXPECT_EQ(rf::gl::glIsTexture(texture_name), k_true);
    EXPECT_EQ(rf::gl::glIsBuffer(buffer_name), k_true);
    EXPECT_EQ(rf::gl::glIsProgram(pipeline_name), k_true);
    EXPECT_EQ(device.frame_ring().resolve(texture), rf::core::EStatus::Ok);
    EXPECT_EQ(device.frame_ring().resolve(buffer), rf::core::EStatus::Ok);
    EXPECT_EQ(device.frame_ring().resolve(pipeline), rf::core::EStatus::Ok);
    expect_clean();

    ASSERT_EQ(device.end_frame(0), rf::core::EStatus::Ok);
    EXPECT_EQ(rf::gl::glIsTexture(texture_name), k_true);
    EXPECT_EQ(device.frame_ring().resolve(texture), rf::core::EStatus::Ok);

    ASSERT_EQ(device.end_frame(1), rf::core::EStatus::Ok);
    EXPECT_EQ(rf::gl::glIsTexture(texture_name), k_false);
    EXPECT_EQ(rf::gl::glIsBuffer(buffer_name), k_false);
    EXPECT_EQ(rf::gl::glIsProgram(pipeline_name), k_false);
    EXPECT_EQ(device.frame_ring().resolve(texture), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.frame_ring().resolve(buffer), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(device.frame_ring().resolve(pipeline), rf::core::EStatus::StaleHandle);
    expect_clean();
    EXPECT_EQ(device.end_frame(1), rf::core::EStatus::Ok);
}

TEST_F(GlDeviceGpu, destructor_deletes_live_and_queued_names)
{
    std::uint32_t live_name = 0;
    std::uint32_t queued_name = 0;

    {
        rf::gl::GlDevice device;
        ASSERT_EQ(device.init(device_desc(2, 1, 1)), rf::core::EStatus::Ok);
        rf::core::TextureHandle live{};
        ASSERT_EQ(
            device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), live),
            rf::core::EStatus::Ok);
        ASSERT_EQ(device.texture_name(live, live_name), rf::core::EStatus::Ok);
        ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
        rf::core::TextureHandle queued{};
        ASSERT_EQ(
            device.create_texture(texture_desc(1, 1, rf::core::ETextureFormat::Rgba8Unorm), queued),
            rf::core::EStatus::Ok);
        ASSERT_EQ(device.texture_name(queued, queued_name), rf::core::EStatus::Ok);
        ASSERT_EQ(device.destroy_texture(queued), rf::core::EStatus::Ok);
        EXPECT_EQ(rf::gl::glIsTexture(queued_name), k_true);
    }

    EXPECT_EQ(rf::gl::glIsTexture(live_name), k_false);
    EXPECT_EQ(rf::gl::glIsTexture(queued_name), k_false);
    expect_clean();
}

TEST(GlDevice, four_frames_then_the_next_epoch_is_full)
{
    rf::gl::GlDevice device;
    rf::gl::GlDeviceDesc desc = device_desc(1, 1, 1);
    desc.frames_in_flight = 4;
    ASSERT_EQ(device.init(desc), rf::core::EStatus::Ok);

    for (std::uint64_t epoch = 0; epoch < 4; ++epoch)
    {
        ASSERT_EQ(device.begin_frame(epoch), rf::core::EStatus::Ok);
    }

    EXPECT_EQ(device.begin_frame(4), rf::core::EStatus::OutOfCapacity);
    ASSERT_EQ(device.begin_frame(3), rf::core::EStatus::Ok);
    ASSERT_EQ(device.end_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(4), rf::core::EStatus::Ok);
}
