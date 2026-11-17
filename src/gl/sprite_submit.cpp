#include "generated/gl_functions.hpp"
#include "gl_device_slots.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#endif
#include <rf/core/EBlendMode.hpp>
#include <rf/core/ELightType.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/light.hpp>
#include <rf/core/light_tile.hpp>
#include <rf/core/material_desc.hpp>
#include <rf/gl/gl_device.hpp>
#include <vector>

namespace
{
    constexpr std::uint32_t k_instance_stride = 56;
    constexpr rf::gl::GLbitfield k_map_write = 0x0002;
    constexpr rf::gl::GLbitfield k_map_invalidate_range = 0x0004;
    constexpr rf::gl::GLbitfield k_map_unsynchronized = 0x0020;
    constexpr rf::gl::GLenum k_sync_gpu_commands_complete = 0x9117;
    constexpr rf::gl::GLbitfield k_sync_flush_commands = 0x00000001;
    constexpr rf::gl::GLuint64 k_timeout_ignored = 0xFFFFFFFFFFFFFFFFull;
    constexpr rf::gl::GLenum k_already_signaled = 0x911A;
    constexpr rf::gl::GLenum k_condition_satisfied = 0x911C;
    constexpr std::uint32_t k_max_directional = rf::core::k_max_directional_lights;
    constexpr std::uint32_t k_max_point = rf::core::k_max_lights_per_tile;
    constexpr std::uint32_t k_tile_texels = 1 + rf::core::k_max_lights_per_tile * 3;
    constexpr rf::gl::GLenum k_float = 0x1406;
    constexpr rf::gl::GLenum k_triangle_strip = 0x0005;
    constexpr rf::gl::GLenum k_blend = 0x0BE2;
    constexpr rf::gl::GLenum k_src_alpha = 0x0302;
    constexpr rf::gl::GLenum k_one_minus_src_alpha = 0x0303;
    constexpr rf::gl::GLenum k_one = 1;
    constexpr rf::gl::GLenum k_depth_test = 0x0B71;
    constexpr rf::gl::GLenum k_cull_face = 0x0B44;
    constexpr rf::gl::GLenum k_scissor_test = 0x0C11;
    constexpr rf::gl::GLenum k_dither = 0x0BD0;
    constexpr rf::gl::GLenum k_framebuffer_srgb = 0x8DB9;
    constexpr rf::gl::GLenum k_color_writemask = 0x0C23;
    constexpr rf::gl::GLenum k_viewport = 0x0BA2;
    constexpr rf::gl::GLenum k_current_program = 0x8B8D;
    constexpr rf::gl::GLenum k_vertex_array_binding = 0x85B5;
    constexpr rf::gl::GLenum k_active_texture = 0x84E0;
    constexpr rf::gl::GLenum k_texture0 = 0x84C0;
    constexpr rf::gl::GLenum k_texture_2d = 0x0DE1;
    constexpr rf::gl::GLenum k_texture_binding_2d = 0x8069;
    constexpr rf::gl::GLenum k_array_buffer = 0x8892;
    constexpr rf::gl::GLenum k_array_buffer_binding = 0x8894;
    constexpr rf::gl::GLenum k_dynamic_draw = 0x88E8;
    constexpr rf::gl::GLenum k_rgba = 0x1908;
    constexpr rf::gl::GLenum k_unsigned_byte = 0x1401;
    constexpr rf::gl::GLenum k_rgba8 = 0x8058;
    constexpr rf::gl::GLenum k_rgba32f = 0x8814;
    constexpr rf::gl::GLenum k_max_texture_size = 0x0D33;
    constexpr rf::gl::GLenum k_texture_min_filter = 0x2801;
    constexpr rf::gl::GLenum k_texture_mag_filter = 0x2800;
    constexpr rf::gl::GLenum k_texture_wrap_s = 0x2802;
    constexpr rf::gl::GLenum k_texture_wrap_t = 0x2803;
    constexpr rf::gl::GLenum k_nearest = 0x2600;
    constexpr rf::gl::GLenum k_clamp_to_edge = 0x812F;
    constexpr rf::gl::GLenum k_draw_buffer = 0x0C01;
    constexpr rf::gl::GLenum k_draw_framebuffer = 0x8CA9;
    constexpr rf::gl::GLenum k_color_encoding = 0x8210;
    constexpr rf::gl::GLenum k_srgb = 0x8C40;
    constexpr rf::gl::GLenum k_blend_src_rgb = 0x80C9;
    constexpr rf::gl::GLenum k_blend_dst_rgb = 0x80C8;
    constexpr rf::gl::GLenum k_blend_src_alpha = 0x80CB;
    constexpr rf::gl::GLenum k_blend_dst_alpha = 0x80CA;

    static_assert(sizeof(rf::core::GpuSpriteInstance) == k_instance_stride);
    static_assert(k_instance_stride % sizeof(std::uint32_t) == 0);

    bool finite_channel(float value)
    {
        const float inf = std::numeric_limits<float>::infinity();
        return value == value && value != inf && value != -inf;
    }

    bool drain_errors()
    {
        if (rf::gl::glGetError == nullptr)
        {
            return false;
        }

        bool failed = false;

        for (;;)
        {
            const rf::gl::GLenum error = rf::gl::glGetError();

            if (error == 0)
            {
                break;
            }

            failed = true;
        }

        return failed;
    }

    void set_cap(rf::gl::GLenum cap, rf::gl::GLboolean enabled)
    {
        if (enabled != 0)
        {
            rf::gl::glEnable(cap);
        }
        else
        {
            rf::gl::glDisable(cap);
        }
    }

    bool fits_int(std::uint32_t value)
    {
        return value <= static_cast<std::uint32_t>(std::numeric_limits<int>::max());
    }

    rf::core::EStatus check_light(const rf::core::Light& light,
                                  std::uint32_t& ambient,
                                  std::uint32_t& directional,
                                  std::uint32_t& points,
                                  bool tiled)
    {
        const rf::core::ELightType type = light.type;

        if (type != rf::core::ELightType::Ambient && type != rf::core::ELightType::Directional &&
            type != rf::core::ELightType::Point && type != rf::core::ELightType::Spot)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const float fields[] = {
            light.position_x,
            light.position_y,
            light.direction_x,
            light.direction_y,
            light.color_r,
            light.color_g,
            light.color_b,
            light.intensity,
            light.range,
            light.inner_angle,
            light.outer_angle,
        };

        for (const float value : fields)
        {
            if (!finite_channel(value))
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }

        if (!finite_channel(light.color_r * light.intensity) ||
            !finite_channel(light.color_g * light.intensity) ||
            !finite_channel(light.color_b * light.intensity))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (type == rf::core::ELightType::Directional || type == rf::core::ELightType::Spot)
        {
            if (light.direction_x * light.direction_x + light.direction_y * light.direction_y ==
                0.0f)
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }

        if (type == rf::core::ELightType::Point || type == rf::core::ELightType::Spot)
        {
            if (!(light.range > 0.0f))
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }

        if (type == rf::core::ELightType::Spot)
        {
            if (light.inner_angle < 0.0f || light.outer_angle < light.inner_angle)
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }

        if (type == rf::core::ELightType::Ambient)
        {
            ++ambient;

            if (ambient > 1)
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }
        else if (type == rf::core::ELightType::Directional)
        {
            ++directional;

            if (directional > rf::core::k_max_directional_lights)
            {
                return rf::core::EStatus::OutOfCapacity;
            }
        }
        else
        {
            ++points;

            if (!tiled && points > rf::core::k_max_lights_per_tile)
            {
                return rf::core::EStatus::OutOfCapacity;
            }
        }

        return rf::core::EStatus::Ok;
    }

    // Exponent 0xff is NaN or an infinity. MSVC left the fused copy scalar, so x86
    // stores each cache line with SSE2. The check stays outside the inner loop.
    // The word count is a multiple of 14, so the tail is scalar.
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    bool copy_finite_instances(const unsigned char* src, unsigned char* dst, std::size_t word_count)
    {
        constexpr std::size_t k_block = 4096;
        constexpr std::size_t k_line = 64;
        const __m128i exponent = _mm_set1_epi32(0x7f800000);
        const std::size_t bytes = word_count * sizeof(std::uint32_t);
        std::size_t offset = 0;

        while (offset + k_block <= bytes)
        {
            __m128i bad = _mm_setzero_si128();

            for (std::size_t index = 0; index < k_block; index += k_line)
            {
                const unsigned char* in = src + offset + index;
                unsigned char* out = dst + offset + index;
                const __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(in));
                const __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 16));
                const __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 32));
                const __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 48));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out), v0);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 16), v1);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 32), v2);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 48), v3);
                bad = _mm_or_si128(bad, _mm_cmpeq_epi32(_mm_and_si128(v0, exponent), exponent));
                bad = _mm_or_si128(bad, _mm_cmpeq_epi32(_mm_and_si128(v1, exponent), exponent));
                bad = _mm_or_si128(bad, _mm_cmpeq_epi32(_mm_and_si128(v2, exponent), exponent));
                bad = _mm_or_si128(bad, _mm_cmpeq_epi32(_mm_and_si128(v3, exponent), exponent));
            }

            if (_mm_movemask_epi8(bad) != 0)
            {
                return false;
            }

            offset += k_block;
        }

        constexpr std::uint32_t k_exponent = 0x7f800000u;
        std::uint32_t bad = 0;

        for (std::size_t index = offset / sizeof(std::uint32_t); index < word_count; ++index)
        {
            std::uint32_t bits = 0;
            const std::size_t byte = index * sizeof(bits);
            std::memcpy(&bits, src + byte, sizeof(bits));
            std::memcpy(dst + byte, &bits, sizeof(bits));
            const std::uint32_t diff = (bits & k_exponent) ^ k_exponent;
            bad |= (diff - 1u) >> 31;
        }

        return bad == 0;
    }
#else
    bool copy_finite_instances(const unsigned char* src, unsigned char* dst, std::size_t word_count)
    {
        constexpr std::size_t k_block = 1024;
        constexpr std::uint32_t k_exponent = 0x7f800000u;
        std::size_t offset = 0;

        while (offset + k_block <= word_count)
        {
            std::uint32_t bad = 0;

            for (std::size_t index = 0; index < k_block; ++index)
            {
                std::uint32_t bits = 0;
                const std::size_t byte = (offset + index) * sizeof(bits);
                std::memcpy(&bits, src + byte, sizeof(bits));
                std::memcpy(dst + byte, &bits, sizeof(bits));
                const std::uint32_t diff = (bits & k_exponent) ^ k_exponent;
                bad |= (diff - 1u) >> 31;
            }

            if (bad != 0)
            {
                return false;
            }

            offset += k_block;
        }

        std::uint32_t bad = 0;

        for (std::size_t index = offset; index < word_count; ++index)
        {
            std::uint32_t bits = 0;
            const std::size_t byte = index * sizeof(bits);
            std::memcpy(&bits, src + byte, sizeof(bits));
            std::memcpy(dst + byte, &bits, sizeof(bits));
            const std::uint32_t diff = (bits & k_exponent) ^ k_exponent;
            bad |= (diff - 1u) >> 31;
        }

        return bad == 0;
    }
#endif

    struct SpriteLocations
    {
        rf::gl::GLint clip = -1;
        rf::gl::GLint albedo = -1;
        rf::gl::GLint normal = -1;
        rf::gl::GLint ambient = -1;
        rf::gl::GLint directional_count = -1;
        rf::gl::GLint directional_dir = -1;
        rf::gl::GLint directional_color = -1;
        rf::gl::GLint point_count = -1;
        rf::gl::GLint point_pos = -1;
        rf::gl::GLint point_color = -1;
        rf::gl::GLint point_spot = -1;
        rf::gl::GLint tile_lights = -1;
        rf::gl::GLint use_tiles = -1;
        rf::gl::GLint tiles_x = -1;
        rf::gl::GLint tiles_y = -1;
        rf::gl::GLint viewport_x = -1;
        rf::gl::GLint viewport_y = -1;
        rf::gl::GLint alpha_cutoff = -1;
        rf::gl::GLint premultiply = -1;
        rf::gl::GLint encode_srgb = -1;
    };

    bool fill_locations(rf::gl::GLuint program, SpriteLocations& out)
    {
        out.clip = rf::gl::glGetUniformLocation(program, "rf_clip");
        out.albedo = rf::gl::glGetUniformLocation(program, "rf_albedo");
        out.normal = rf::gl::glGetUniformLocation(program, "rf_normal");
        out.ambient = rf::gl::glGetUniformLocation(program, "rf_ambient");
        out.directional_count = rf::gl::glGetUniformLocation(program, "rf_directional_count");
        out.directional_dir = rf::gl::glGetUniformLocation(program, "rf_directional_dir");
        out.directional_color = rf::gl::glGetUniformLocation(program, "rf_directional_color");
        out.point_count = rf::gl::glGetUniformLocation(program, "rf_point_count");
        out.point_pos = rf::gl::glGetUniformLocation(program, "rf_point_pos");
        out.point_color = rf::gl::glGetUniformLocation(program, "rf_point_color");
        out.point_spot = rf::gl::glGetUniformLocation(program, "rf_point_spot");
        out.tile_lights = rf::gl::glGetUniformLocation(program, "rf_tile_lights");
        out.use_tiles = rf::gl::glGetUniformLocation(program, "rf_use_tiles");
        out.tiles_x = rf::gl::glGetUniformLocation(program, "rf_tiles_x");
        out.tiles_y = rf::gl::glGetUniformLocation(program, "rf_tiles_y");
        out.viewport_x = rf::gl::glGetUniformLocation(program, "rf_viewport_x");
        out.viewport_y = rf::gl::glGetUniformLocation(program, "rf_viewport_y");
        out.alpha_cutoff = rf::gl::glGetUniformLocation(program, "rf_alpha_cutoff");
        out.premultiply = rf::gl::glGetUniformLocation(program, "rf_premultiply");
        out.encode_srgb = rf::gl::glGetUniformLocation(program, "rf_encode_srgb");
        return out.clip >= 0 && out.albedo >= 0 && out.normal >= 0 && out.ambient >= 0 &&
               out.directional_count >= 0 && out.directional_dir >= 0 &&
               out.directional_color >= 0 && out.point_count >= 0 && out.point_pos >= 0 &&
               out.point_color >= 0 && out.point_spot >= 0 && out.tile_lights >= 0 &&
               out.use_tiles >= 0 && out.tiles_x >= 0 && out.tiles_y >= 0 && out.viewport_x >= 0 &&
               out.viewport_y >= 0 && out.alpha_cutoff >= 0 && out.premultiply >= 0 &&
               out.encode_srgb >= 0;
    }

    struct DrawGuard
    {
        DrawGuard() = default;

        bool active = false;
        rf::gl::GLint viewport[4] = {};
        rf::gl::GLint program = 0;
        rf::gl::GLint vertex_array = 0;
        rf::gl::GLint array_buffer = 0;
        rf::gl::GLint active_texture = 0;
        rf::gl::GLint texture0 = 0;
        rf::gl::GLint texture1 = 0;
        rf::gl::GLint texture2 = 0;
        rf::gl::GLboolean blend = 0;
        rf::gl::GLboolean depth = 0;
        rf::gl::GLboolean cull = 0;
        rf::gl::GLboolean scissor = 0;
        rf::gl::GLboolean dither = 0;
        rf::gl::GLboolean srgb = 0;
        rf::gl::GLboolean color[4] = {};
        rf::gl::GLint src_rgb = 0;
        rf::gl::GLint dst_rgb = 0;
        rf::gl::GLint src_alpha = 0;
        rf::gl::GLint dst_alpha = 0;

        ~DrawGuard()
        {
            restore();
        }

        DrawGuard(const DrawGuard&) = delete;
        DrawGuard& operator=(const DrawGuard&) = delete;

        bool begin()
        {
            rf::gl::glGetIntegerv(k_viewport, viewport);
            rf::gl::glGetIntegerv(k_current_program, &program);
            rf::gl::glGetIntegerv(k_vertex_array_binding, &vertex_array);
            rf::gl::glGetIntegerv(k_array_buffer_binding, &array_buffer);
            rf::gl::glGetIntegerv(k_active_texture, &active_texture);
            rf::gl::glActiveTexture(k_texture0);
            rf::gl::glGetIntegerv(k_texture_binding_2d, &texture0);
            rf::gl::glActiveTexture(k_texture0 + 1);
            rf::gl::glGetIntegerv(k_texture_binding_2d, &texture1);
            rf::gl::glActiveTexture(k_texture0 + 2);
            rf::gl::glGetIntegerv(k_texture_binding_2d, &texture2);
            rf::gl::glActiveTexture(static_cast<rf::gl::GLenum>(active_texture));
            blend = rf::gl::glIsEnabled(k_blend);
            depth = rf::gl::glIsEnabled(k_depth_test);
            cull = rf::gl::glIsEnabled(k_cull_face);
            scissor = rf::gl::glIsEnabled(k_scissor_test);
            dither = rf::gl::glIsEnabled(k_dither);
            srgb = rf::gl::glIsEnabled(k_framebuffer_srgb);
            rf::gl::glGetBooleanv(k_color_writemask, color);
            rf::gl::glGetIntegerv(k_blend_src_rgb, &src_rgb);
            rf::gl::glGetIntegerv(k_blend_dst_rgb, &dst_rgb);
            rf::gl::glGetIntegerv(k_blend_src_alpha, &src_alpha);
            rf::gl::glGetIntegerv(k_blend_dst_alpha, &dst_alpha);

            if (drain_errors())
            {
                return false;
            }

            active = true;
            return true;
        }

        void restore()
        {
            if (!active)
            {
                return;
            }

            active = false;
            rf::gl::glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            rf::gl::glUseProgram(static_cast<rf::gl::GLuint>(program));
            rf::gl::glBindVertexArray(static_cast<rf::gl::GLuint>(vertex_array));
            rf::gl::glBindBuffer(k_array_buffer, static_cast<rf::gl::GLuint>(array_buffer));
            rf::gl::glActiveTexture(k_texture0);
            rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(texture0));
            rf::gl::glActiveTexture(k_texture0 + 1);
            rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(texture1));
            rf::gl::glActiveTexture(k_texture0 + 2);
            rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(texture2));
            rf::gl::glActiveTexture(static_cast<rf::gl::GLenum>(active_texture));
            set_cap(k_blend, blend);
            set_cap(k_depth_test, depth);
            set_cap(k_cull_face, cull);
            set_cap(k_scissor_test, scissor);
            set_cap(k_dither, dither);
            set_cap(k_framebuffer_srgb, srgb);
            rf::gl::glColorMask(color[0], color[1], color[2], color[3]);
            rf::gl::glBlendFuncSeparate(static_cast<rf::gl::GLenum>(src_rgb),
                                        static_cast<rf::gl::GLenum>(dst_rgb),
                                        static_cast<rf::gl::GLenum>(src_alpha),
                                        static_cast<rf::gl::GLenum>(dst_alpha));
        }
    };

    void enable_instance_attribs()
    {
        for (rf::gl::GLuint location = 0; location < 4; ++location)
        {
            rf::gl::glEnableVertexAttribArray(location);
            rf::gl::glVertexAttribDivisor(location, 1);
        }
    }

    void bind_attribs(std::uint32_t first_instance)
    {
        const auto base = static_cast<std::uintptr_t>(first_instance) * k_instance_stride;
        constexpr rf::gl::GLint k_components[] = {4, 4, 4, 2};
        constexpr std::uintptr_t k_offsets[] = {0, 16, 32, 48};

        for (rf::gl::GLuint location = 0; location < 4; ++location)
        {
            rf::gl::glVertexAttribPointer(
                location,
                k_components[location],
                k_float,
                0,
                static_cast<rf::gl::GLsizei>(k_instance_stride),
                reinterpret_cast<const void*>(base + k_offsets[location]));
        }
    }

    void pack_lights(const rf::core::CommandStream& stream,
                     float ambient[3],
                     float directional_dir[k_max_directional * 4],
                     float directional_color[k_max_directional * 4],
                     std::uint32_t& directional_count,
                     float point_pos[k_max_point * 4],
                     float point_color[k_max_point * 4],
                     float point_spot[k_max_point * 4],
                     std::uint32_t& point_count)
    {
        ambient[0] = 0.0f;
        ambient[1] = 0.0f;
        ambient[2] = 0.0f;
        directional_count = 0;
        point_count = 0;

        for (std::uint32_t i = 0; i < k_max_point; ++i)
        {
            point_pos[i * 4 + 2] = 1.0f;
        }

        for (std::uint32_t i = 0; i < stream.light_count; ++i)
        {
            const rf::core::Light& light = stream.lights[i];
            const float red = light.color_r * light.intensity;
            const float green = light.color_g * light.intensity;
            const float blue = light.color_b * light.intensity;

            if (light.type == rf::core::ELightType::Ambient)
            {
                ambient[0] = red;
                ambient[1] = green;
                ambient[2] = blue;
                continue;
            }

            if (light.type == rf::core::ELightType::Directional)
            {
                float* dir = directional_dir + directional_count * 4;
                float* color = directional_color + directional_count * 4;
                dir[0] = light.direction_x;
                dir[1] = light.direction_y;
                color[0] = red;
                color[1] = green;
                color[2] = blue;
                ++directional_count;
                continue;
            }

            if (stream.tile_count > 0 || point_count >= k_max_point)
            {
                continue;
            }

            float* pos = point_pos + point_count * 4;
            float* color = point_color + point_count * 4;
            float* spot = point_spot + point_count * 4;
            pos[0] = light.position_x;
            pos[1] = light.position_y;
            pos[2] = light.range;
            pos[3] = light.type == rf::core::ELightType::Spot ? 1.0f : 0.0f;
            color[0] = red;
            color[1] = green;
            color[2] = blue;
            spot[0] = light.direction_x;
            spot[1] = light.direction_y;
            spot[2] = light.inner_angle;
            spot[3] = light.outer_angle;
            ++point_count;
        }
    }
} // namespace

namespace rf::gl
{
    const char* GlDevice::sprite_vertex()
    {
        return R"glsl(#version 410 core
layout(location = 0) in vec4 rf_world0;
layout(location = 1) in vec4 rf_world1;
layout(location = 2) in vec4 rf_uvcolor;
layout(location = 3) in vec2 rf_color;
uniform mat4 rf_clip;
out vec2 rf_uv;
out vec4 rf_tint;
out vec2 rf_tangent;
out vec2 rf_bitangent;
out vec2 rf_world;
void main()
{
    float x = ((gl_VertexID & 1) == 0) ? -0.5 : 0.5;
    float y = (gl_VertexID < 2) ? -0.5 : 0.5;
    vec2 local = vec2(x, y);
    float xx = rf_world0.x;
    float xy = rf_world0.y;
    float tx = rf_world0.z;
    float yx = rf_world0.w;
    float yy = rf_world1.x;
    float ty = rf_world1.y;
    vec2 world = vec2(xx * local.x + xy * local.y + tx, yx * local.x + yy * local.y + ty);
    vec2 corner = local + vec2(0.5);
    rf_uv = vec2(mix(rf_world1.z, rf_uvcolor.x, corner.x), mix(rf_world1.w, rf_uvcolor.y, corner.y));
    rf_tint = vec4(rf_uvcolor.z, rf_uvcolor.w, rf_color.x, rf_color.y);
    rf_tangent = vec2(xx, yx);
    rf_bitangent = vec2(xy, yy);
    rf_world = world;
    gl_Position = rf_clip * vec4(world, 0.0, 1.0);
}
)glsl";
    }

    const char* GlDevice::sprite_fragment()
    {
        return R"glsl(#version 410 core
in vec2 rf_uv;
in vec4 rf_tint;
in vec2 rf_tangent;
in vec2 rf_bitangent;
in vec2 rf_world;
layout(location = 0) out vec4 rf_color;
uniform sampler2D rf_albedo;
uniform sampler2D rf_normal;
uniform vec3 rf_ambient;
uniform int rf_directional_count;
uniform vec4 rf_directional_dir[4];
uniform vec4 rf_directional_color[4];
uniform int rf_point_count;
uniform vec4 rf_point_pos[16];
uniform vec4 rf_point_color[16];
uniform vec4 rf_point_spot[16];
uniform sampler2D rf_tile_lights;
uniform int rf_use_tiles;
uniform int rf_tiles_x;
uniform int rf_tiles_y;
uniform int rf_viewport_x;
uniform int rf_viewport_y;
uniform float rf_alpha_cutoff;
uniform int rf_premultiply;
uniform int rf_encode_srgb;

vec2 unit_or(vec2 v, vec2 fallback)
{
    float len2 = dot(v, v);

    if (len2 == 0.0)
    {
        return fallback;
    }

    return v / sqrt(len2);
}

float encode_channel(float c)
{
    if (c <= 0.0031308)
    {
        return c * 12.92;
    }

    return 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

vec3 shade(vec3 n)
{
    vec3 sum = rf_ambient;

    for (int i = 0; i < 4; ++i)
    {
        if (i >= rf_directional_count)
        {
            break;
        }

        vec2 travel = rf_directional_dir[i].xy;
        float len2 = dot(travel, travel);

        if (len2 == 0.0)
        {
            continue;
        }

        vec3 light = -vec3(travel / sqrt(len2), 0.0);
        sum += rf_directional_color[i].rgb * max(dot(n, light), 0.0);
    }

    if (rf_use_tiles != 0)
    {
        int tx = int(gl_FragCoord.x) - rf_viewport_x;
        int ty = int(gl_FragCoord.y) - rf_viewport_y;
        tx = tx / 128;
        ty = ty / 128;

        if (tx < 0)
        {
            tx = 0;
        }

        if (ty < 0)
        {
            ty = 0;
        }

        if (tx >= rf_tiles_x)
        {
            tx = rf_tiles_x - 1;
        }

        if (ty >= rf_tiles_y)
        {
            ty = rf_tiles_y - 1;
        }

        int tile = ty * rf_tiles_x + tx;
        float count = texelFetch(rf_tile_lights, ivec2(0, tile), 0).r;

        for (int s = 0; s < 16; ++s)
        {
            if (float(s) >= count)
            {
                break;
            }

            int base = 1 + s * 3;
            vec4 pos = texelFetch(rf_tile_lights, ivec2(base, tile), 0);
            vec4 color = texelFetch(rf_tile_lights, ivec2(base + 1, tile), 0);
            vec4 spot_v = texelFetch(rf_tile_lights, ivec2(base + 2, tile), 0);
            vec2 to_light = pos.xy - rf_world;
            float dist2 = dot(to_light, to_light);
            bool spot = pos.w > 0.5;
            vec3 light = vec3(0.0, 0.0, 1.0);
            float atten = 1.0;

            if (dist2 == 0.0)
            {
                if (spot)
                {
                    atten = 0.0;
                }
            }
            else
            {
                float dist = sqrt(dist2);
                light = vec3(to_light / dist, 0.0);
                float falloff = clamp(1.0 - dist / pos.z, 0.0, 1.0);
                atten = falloff * falloff;

                if (spot)
                {
                    vec2 axis = spot_v.xy;
                    float axis2 = dot(axis, axis);

                    if (axis2 == 0.0)
                    {
                        atten = 0.0;
                    }
                    else
                    {
                        vec3 axis_n = vec3(axis / sqrt(axis2), 0.0);
                        float cos_theta = dot(-light, axis_n);
                        float cos_inner = cos(spot_v.z);
                        float cos_outer = cos(spot_v.w);
                        float cone = 0.0;

                        if (cos_theta >= cos_outer)
                        {
                            if (cos_inner <= cos_outer)
                            {
                                cone = 1.0;
                            }
                            else
                            {
                                cone = clamp((cos_theta - cos_outer) / (cos_inner - cos_outer), 0.0, 1.0);
                            }
                        }

                        atten *= cone;
                    }
                }
            }

            sum += color.rgb * atten * max(dot(n, light), 0.0);
        }
    }
    else
    {
    for (int i = 0; i < 16; ++i)
    {
        if (i >= rf_point_count)
        {
            break;
        }

        vec2 to_light = rf_point_pos[i].xy - rf_world;
        float dist2 = dot(to_light, to_light);
        bool spot = rf_point_pos[i].w > 0.5;
        vec3 light = vec3(0.0, 0.0, 1.0);
        float atten = 1.0;

        if (dist2 == 0.0)
        {
            if (spot)
            {
                atten = 0.0;
            }
        }
        else
        {
            float dist = sqrt(dist2);
            light = vec3(to_light / dist, 0.0);
            float falloff = clamp(1.0 - dist / rf_point_pos[i].z, 0.0, 1.0);
            atten = falloff * falloff;

            if (spot)
            {
                vec2 axis = rf_point_spot[i].xy;
                float axis2 = dot(axis, axis);

                if (axis2 == 0.0)
                {
                    atten = 0.0;
                }
                else
                {
                    vec3 axis_n = vec3(axis / sqrt(axis2), 0.0);
                    float cos_theta = dot(-light, axis_n);
                    float cos_inner = cos(rf_point_spot[i].z);
                    float cos_outer = cos(rf_point_spot[i].w);
                    float cone = 0.0;

                    if (cos_theta >= cos_outer)
                    {
                        if (cos_inner <= cos_outer)
                        {
                            cone = 1.0;
                        }
                        else
                        {
                            cone = clamp((cos_theta - cos_outer) / (cos_inner - cos_outer), 0.0, 1.0);
                        }
                    }

                    atten *= cone;
                }
            }
        }

        sum += rf_point_color[i].rgb * atten * max(dot(n, light), 0.0);
        }
    }

    return sum;
}

void main()
{
    vec2 tangent = unit_or(rf_tangent, vec2(1.0, 0.0));
    vec2 bitangent = unit_or(rf_bitangent, vec2(0.0, 1.0));
    vec3 sampled = texture(rf_normal, rf_uv).rgb * 2.0 - 1.0;

    if (dot(sampled, sampled) == 0.0)
    {
        sampled = vec3(0.0, 0.0, 1.0);
    }
    else
    {
        sampled = normalize(sampled);
    }

    vec3 n = vec3(tangent * sampled.x + bitangent * sampled.y, sampled.z);

    if (dot(n, n) == 0.0)
    {
        n = vec3(0.0, 0.0, 1.0);
    }
    else
    {
        n = normalize(n);
    }

    vec4 albedo = texture(rf_albedo, rf_uv);
    vec3 linear = albedo.rgb * rf_tint.rgb * shade(n);
    float alpha = albedo.a * rf_tint.a;

    if (rf_alpha_cutoff > 0.0 && alpha < rf_alpha_cutoff)
    {
        discard;
    }

    linear = clamp(linear, 0.0, 1.0);

    if (rf_premultiply != 0)
    {
        linear *= clamp(alpha, 0.0, 1.0);
    }

    if (rf_encode_srgb != 0)
    {
        linear = vec3(encode_channel(linear.r), encode_channel(linear.g), encode_channel(linear.b));
    }

    rf_color = vec4(linear, clamp(alpha, 0.0, 1.0));
}
)glsl";
    }

    bool GlDevice::draw_procs() const
    {
        return rf::gl::glGetError != nullptr && rf::gl::glGenVertexArrays != nullptr &&
               rf::gl::glDeleteVertexArrays != nullptr && rf::gl::glBindVertexArray != nullptr &&
               rf::gl::glGenBuffers != nullptr && rf::gl::glDeleteBuffers != nullptr &&
               rf::gl::glBindBuffer != nullptr && rf::gl::glBufferData != nullptr &&
               rf::gl::glMapBufferRange != nullptr && rf::gl::glUnmapBuffer != nullptr &&
               rf::gl::glFenceSync != nullptr && rf::gl::glClientWaitSync != nullptr &&
               rf::gl::glDeleteSync != nullptr && rf::gl::glVertexAttribPointer != nullptr &&
               rf::gl::glEnableVertexAttribArray != nullptr &&
               rf::gl::glVertexAttribDivisor != nullptr &&
               rf::gl::glDrawArraysInstanced != nullptr && rf::gl::glUseProgram != nullptr &&
               rf::gl::glGetUniformLocation != nullptr && rf::gl::glUniformMatrix4fv != nullptr &&
               rf::gl::glUniform4fv != nullptr && rf::gl::glUniform3fv != nullptr &&
               rf::gl::glUniform1i != nullptr && rf::gl::glUniform1f != nullptr &&
               rf::gl::glActiveTexture != nullptr && rf::gl::glBindTexture != nullptr &&
               rf::gl::glGenTextures != nullptr && rf::gl::glDeleteTextures != nullptr &&
               rf::gl::glTexParameteri != nullptr && rf::gl::glTexImage2D != nullptr &&
               rf::gl::glTexSubImage2D != nullptr && rf::gl::glViewport != nullptr &&
               rf::gl::glGetIntegerv != nullptr && rf::gl::glEnable != nullptr &&
               rf::gl::glDisable != nullptr && rf::gl::glIsEnabled != nullptr &&
               rf::gl::glBlendFunc != nullptr && rf::gl::glBlendFuncSeparate != nullptr &&
               rf::gl::glColorMask != nullptr && rf::gl::glGetBooleanv != nullptr &&
               rf::gl::glGetFramebufferAttachmentParameteriv != nullptr;
    }

    void GlDevice::release_draw_objects()
    {
        bool touched = false;

        if (rf::gl::glDeleteSync != nullptr)
        {
            for (std::uint32_t i = 0; i < k_instance_ring; ++i)
            {
                if (instance_fences_[i] == nullptr)
                {
                    continue;
                }

                rf::gl::glDeleteSync(static_cast<rf::gl::GLsync>(instance_fences_[i]));
                instance_fences_[i] = nullptr;
                touched = true;
            }
        }

        if (quad_array_ != 0 && rf::gl::glDeleteVertexArrays != nullptr)
        {
            rf::gl::glDeleteVertexArrays(1, &quad_array_);
            quad_array_ = 0;
            touched = true;
        }

        if (rf::gl::glDeleteBuffers != nullptr)
        {
            for (std::uint32_t i = 0; i < k_instance_ring; ++i)
            {
                if (instance_names_[i] == 0)
                {
                    continue;
                }

                rf::gl::glDeleteBuffers(1, &instance_names_[i]);
                instance_names_[i] = 0;
                instance_bytes_[i] = 0;
                touched = true;
            }
        }

        if (white_name_ != 0 && rf::gl::glDeleteTextures != nullptr)
        {
            rf::gl::glDeleteTextures(1, &white_name_);
            white_name_ = 0;
            touched = true;
        }

        if (tile_name_ != 0 && rf::gl::glDeleteTextures != nullptr)
        {
            rf::gl::glDeleteTextures(1, &tile_name_);
            tile_name_ = 0;
            tile_width_ = 0;
            tile_height_ = 0;
            touched = true;
        }

        if (touched)
        {
            drain_errors();
        }
    }

    rf::core::EStatus GlDevice::validate_draws(const rf::core::CommandStream& stream) const
    {
        if (stream.draws == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (stream.viewport_width == 0 || stream.viewport_height == 0)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!fits_int(stream.viewport_x) || !fits_int(stream.viewport_y) ||
            !fits_int(stream.viewport_width) || !fits_int(stream.viewport_height))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < 16; ++i)
        {
            if (!finite_channel(stream.camera.clip[i]))
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }

        if (stream.light_count > rf::core::k_max_lights)
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (stream.light_count > 0 && stream.lights == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const bool tiled = stream.tile_count > 0;
        std::uint32_t ambient = 0;
        std::uint32_t directional = 0;
        std::uint32_t points = 0;

        for (std::uint32_t i = 0; i < stream.light_count; ++i)
        {
            const rf::core::EStatus light =
                check_light(stream.lights[i], ambient, directional, points, tiled);

            if (light != rf::core::EStatus::Ok)
            {
                return light;
            }
        }

        if (tiled)
        {
            if (stream.tiles == nullptr || stream.tiles_x == 0 || stream.tiles_y == 0)
            {
                return rf::core::EStatus::InvalidArgument;
            }

            if (stream.tiles_y > (std::numeric_limits<std::uint32_t>::max() / stream.tiles_x))
            {
                return rf::core::EStatus::InvalidArgument;
            }

            if (stream.tiles_x * stream.tiles_y != stream.tile_count)
            {
                return rf::core::EStatus::InvalidArgument;
            }

            const std::uint32_t expect_x =
                stream.viewport_width / rf::core::k_tile_size +
                (stream.viewport_width % rf::core::k_tile_size == 0 ? 0u : 1u);
            const std::uint32_t expect_y =
                stream.viewport_height / rf::core::k_tile_size +
                (stream.viewport_height % rf::core::k_tile_size == 0 ? 0u : 1u);

            if (stream.tiles_x != expect_x || stream.tiles_y != expect_y)
            {
                return rf::core::EStatus::InvalidArgument;
            }

            for (std::uint32_t tile_index = 0; tile_index < stream.tile_count; ++tile_index)
            {
                const rf::core::LightTile& tile = stream.tiles[tile_index];

                if (tile.count > rf::core::k_max_lights_per_tile)
                {
                    return rf::core::EStatus::InvalidArgument;
                }

                for (std::uint32_t slot = 0; slot < tile.count; ++slot)
                {
                    const std::uint32_t index = tile.indices[slot];

                    if (index >= stream.light_count)
                    {
                        return rf::core::EStatus::InvalidArgument;
                    }

                    const rf::core::ELightType type = stream.lights[index].type;

                    if (type != rf::core::ELightType::Point && type != rf::core::ELightType::Spot)
                    {
                        return rf::core::EStatus::InvalidArgument;
                    }
                }
            }
        }

        if (stream.material_count > 0 && stream.materials == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (stream.instance_count > 0 && stream.instances == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        for (std::uint32_t draw_index = 0; draw_index < stream.draw_count; ++draw_index)
        {
            const rf::core::DrawSpritesCommand& draw = stream.draws[draw_index];

            if (draw.instance_count > 0 &&
                draw.first_instance >
                    (std::numeric_limits<std::uint32_t>::max() - draw.instance_count))
            {
                return rf::core::EStatus::InvalidArgument;
            }

            if (draw.first_instance + draw.instance_count > stream.instance_count)
            {
                return rf::core::EStatus::InvalidArgument;
            }
        }

        if (stream.instance_count > instance_capacity_)
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (instance_capacity_ > (std::numeric_limits<std::uint32_t>::max() / k_instance_stride))
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        const std::uint64_t bytes =
            static_cast<std::uint64_t>(instance_capacity_) * k_instance_stride;

        if (bytes > static_cast<std::uint64_t>(std::numeric_limits<rf::gl::GLsizeiptr>::max()))
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (stream.instance_count >
            static_cast<std::uint32_t>(std::numeric_limits<rf::gl::GLsizei>::max()))
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        for (std::uint32_t draw_index = 0; draw_index < stream.draw_count; ++draw_index)
        {
            const rf::core::DrawSpritesCommand& draw = stream.draws[draw_index];

            if (draw.material.index >= stream.material_count || draw.material.generation != 1)
            {
                return rf::core::EStatus::StaleHandle;
            }

            const rf::core::MaterialDesc& material = stream.materials[draw.material.index];

            if (material.normal.generation == 0)
            {
                return rf::core::EStatus::InvalidArgument;
            }

            if (!texture_live(material.normal))
            {
                return rf::core::EStatus::StaleHandle;
            }

            if (material.albedo.generation != 0 && !texture_live(material.albedo))
            {
                return rf::core::EStatus::StaleHandle;
            }

            if (!pipeline_live(draw.pipeline))
            {
                return rf::core::EStatus::StaleHandle;
            }
        }

        if (open_count_ == 0)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::ensure_draw_objects()
    {
        drain_errors();

        if (quad_array_ == 0)
        {
            rf::gl::GLuint name = 0;
            rf::gl::glGenVertexArrays(1, &name);

            if (name == 0 || drain_errors())
            {
                if (name != 0)
                {
                    rf::gl::glDeleteVertexArrays(1, &name);
                }

                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            quad_array_ = name;
        }

        if (white_name_ == 0)
        {
            rf::gl::GLint previous = 0;
            rf::gl::glGetIntegerv(k_texture_binding_2d, &previous);
            rf::gl::GLuint name = 0;
            rf::gl::glGenTextures(1, &name);

            if (name == 0 || drain_errors())
            {
                if (name != 0)
                {
                    rf::gl::glDeleteTextures(1, &name);
                }

                rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(previous));
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            const std::uint8_t white[4] = {255, 255, 255, 255};
            rf::gl::glBindTexture(k_texture_2d, name);
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_min_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_mag_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_wrap_s,
                                    static_cast<rf::gl::GLint>(k_clamp_to_edge));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_wrap_t,
                                    static_cast<rf::gl::GLint>(k_clamp_to_edge));
            rf::gl::glTexImage2D(k_texture_2d,
                                 0,
                                 static_cast<rf::gl::GLint>(k_rgba8),
                                 1,
                                 1,
                                 0,
                                 k_rgba,
                                 k_unsigned_byte,
                                 white);
            rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(previous));

            if (drain_errors())
            {
                rf::gl::glDeleteTextures(1, &name);
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            white_name_ = name;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::check_draw_programs(const rf::core::CommandStream& stream)
    {
        drain_errors();

        for (std::uint32_t i = 0; i < stream.draw_count; ++i)
        {
            PipelineSlot& slot = pipelines_[stream.draws[i].pipeline.index];

            if (slot.locations_ready != 0)
            {
                continue;
            }

            SpriteLocations locations{};

            if (!fill_locations(slot.name, locations) || drain_errors())
            {
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            slot.loc_clip = locations.clip;
            slot.loc_albedo = locations.albedo;
            slot.loc_normal = locations.normal;
            slot.loc_ambient = locations.ambient;
            slot.loc_directional_count = locations.directional_count;
            slot.loc_directional_dir = locations.directional_dir;
            slot.loc_directional_color = locations.directional_color;
            slot.loc_point_count = locations.point_count;
            slot.loc_point_pos = locations.point_pos;
            slot.loc_point_color = locations.point_color;
            slot.loc_point_spot = locations.point_spot;
            slot.loc_tile_lights = locations.tile_lights;
            slot.loc_use_tiles = locations.use_tiles;
            slot.loc_tiles_x = locations.tiles_x;
            slot.loc_tiles_y = locations.tiles_y;
            slot.loc_viewport_x = locations.viewport_x;
            slot.loc_viewport_y = locations.viewport_y;
            slot.loc_alpha_cutoff = locations.alpha_cutoff;
            slot.loc_premultiply = locations.premultiply;
            slot.loc_encode_srgb = locations.encode_srgb;
            slot.locations_ready = 1;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::prepare_tiles(const rf::core::CommandStream& stream)
    {
        if (rf::gl::glGenTextures == nullptr || rf::gl::glBindTexture == nullptr ||
            rf::gl::glTexImage2D == nullptr || rf::gl::glTexSubImage2D == nullptr ||
            rf::gl::glTexParameteri == nullptr || rf::gl::glDeleteTextures == nullptr ||
            rf::gl::glGetIntegerv == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        if (stream.tile_count == 0 && tile_name_ != 0)
        {
            return rf::core::EStatus::Ok;
        }

        const std::uint32_t width = stream.tile_count == 0 ? 1u : k_tile_texels;
        const std::uint32_t height = stream.tile_count == 0 ? 1u : stream.tile_count;

        if (max_texture_size_ < 0)
        {
            rf::gl::GLint max_size = 0;
            rf::gl::glGetIntegerv(k_max_texture_size, &max_size);

            if (drain_errors() || max_size <= 0)
            {
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            max_texture_size_ = max_size;
        }

        if (width > static_cast<std::uint32_t>(max_texture_size_) ||
            height > static_cast<std::uint32_t>(max_texture_size_))
        {
            return rf::core::EStatus::BackendFailure;
        }

        std::vector<float> texels(static_cast<std::size_t>(width) * height * 4u, 0.0f);

        if (stream.tile_count > 0)
        {
            for (std::uint32_t tile_index = 0; tile_index < stream.tile_count; ++tile_index)
            {
                const rf::core::LightTile& tile = stream.tiles[tile_index];
                float* row =
                    texels.data() + static_cast<std::size_t>(tile_index) * k_tile_texels * 4u;
                row[0] = static_cast<float>(tile.count);

                for (std::uint32_t slot = 0; slot < tile.count; ++slot)
                {
                    const rf::core::Light& light = stream.lights[tile.indices[slot]];
                    float* pos = row + (1u + slot * 3u) * 4u;
                    pos[0] = light.position_x;
                    pos[1] = light.position_y;
                    pos[2] = light.range;
                    pos[3] = light.type == rf::core::ELightType::Spot ? 1.0f : 0.0f;
                    pos[4] = light.color_r * light.intensity;
                    pos[5] = light.color_g * light.intensity;
                    pos[6] = light.color_b * light.intensity;
                    pos[8] = light.direction_x;
                    pos[9] = light.direction_y;
                    pos[10] = light.inner_angle;
                    pos[11] = light.outer_angle;
                }
            }
        }

        rf::gl::GLint previous = 0;
        rf::gl::glGetIntegerv(k_texture_binding_2d, &previous);
        const bool reuse = tile_name_ != 0;

        if (!reuse)
        {
            rf::gl::GLuint name = 0;
            rf::gl::glGenTextures(1, &name);

            if (name == 0 || drain_errors())
            {
                if (name != 0)
                {
                    rf::gl::glDeleteTextures(1, &name);
                }

                rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(previous));
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            tile_name_ = name;
            rf::gl::glBindTexture(k_texture_2d, name);
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_min_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_mag_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_wrap_s,
                                    static_cast<rf::gl::GLint>(k_clamp_to_edge));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_wrap_t,
                                    static_cast<rf::gl::GLint>(k_clamp_to_edge));
        }
        else
        {
            rf::gl::glBindTexture(k_texture_2d, tile_name_);
        }

        if (reuse && width == tile_width_ && height == tile_height_)
        {
            rf::gl::glTexSubImage2D(k_texture_2d,
                                    0,
                                    0,
                                    0,
                                    static_cast<rf::gl::GLsizei>(width),
                                    static_cast<rf::gl::GLsizei>(height),
                                    k_rgba,
                                    k_float,
                                    texels.data());
        }
        else
        {
            rf::gl::glTexImage2D(k_texture_2d,
                                 0,
                                 static_cast<rf::gl::GLint>(k_rgba32f),
                                 static_cast<rf::gl::GLsizei>(width),
                                 static_cast<rf::gl::GLsizei>(height),
                                 0,
                                 k_rgba,
                                 k_float,
                                 texels.data());
        }

        rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(previous));

        if (drain_errors())
        {
            if (!reuse)
            {
                rf::gl::glDeleteTextures(1, &tile_name_);
                tile_name_ = 0;
            }

            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        tile_width_ = width;
        tile_height_ = height;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::write_instance_segment(const rf::core::GpuSpriteInstance* instances,
                                                       std::uint32_t count,
                                                       std::uint32_t& segment)
    {
        segment = instance_ring_;
        const rf::gl::GLsizeiptr bytes =
            static_cast<rf::gl::GLsizeiptr>(static_cast<std::uint64_t>(count) * k_instance_stride);
        const auto byte_count = static_cast<std::uint32_t>(bytes);

        if (instance_fences_[segment] != nullptr)
        {
            const auto sync = static_cast<rf::gl::GLsync>(instance_fences_[segment]);
            const rf::gl::GLenum result =
                rf::gl::glClientWaitSync(sync, k_sync_flush_commands, k_timeout_ignored);

            if (result != k_already_signaled && result != k_condition_satisfied)
            {
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            rf::gl::glDeleteSync(sync);
            instance_fences_[segment] = nullptr;

            if (drain_errors())
            {
                return rf::core::EStatus::BackendFailure;
            }
        }

        if (instance_names_[segment] == 0 || byte_count > instance_bytes_[segment])
        {
            if (instance_names_[segment] == 0)
            {
                rf::gl::GLuint name = 0;
                rf::gl::glGenBuffers(1, &name);

                if (name == 0 || drain_errors())
                {
                    if (name != 0)
                    {
                        rf::gl::glDeleteBuffers(1, &name);
                    }

                    drain_errors();
                    return rf::core::EStatus::BackendFailure;
                }

                instance_names_[segment] = name;
            }

            rf::gl::glBindBuffer(k_array_buffer, instance_names_[segment]);
            rf::gl::glBufferData(k_array_buffer, bytes, nullptr, k_dynamic_draw);

            if (drain_errors())
            {
                drain_errors();
                return rf::core::EStatus::BackendFailure;
            }

            instance_bytes_[segment] = byte_count;
        }
        else
        {
            rf::gl::glBindBuffer(k_array_buffer, instance_names_[segment]);
        }

        void* mapped =
            rf::gl::glMapBufferRange(k_array_buffer,
                                     0,
                                     bytes,
                                     k_map_write | k_map_invalidate_range | k_map_unsynchronized);

        if (mapped == nullptr || drain_errors())
        {
            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        constexpr std::size_t k_words = k_instance_stride / sizeof(std::uint32_t);
        const bool finite = copy_finite_instances(reinterpret_cast<const unsigned char*>(instances),
                                                  static_cast<unsigned char*>(mapped),
                                                  static_cast<std::size_t>(count) * k_words);
        const rf::gl::GLboolean unmapped = rf::gl::glUnmapBuffer(k_array_buffer);

        if (unmapped == 0 || drain_errors())
        {
            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        if (!finite)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        instance_ring_ = (segment + 1u) % k_instance_ring;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::fence_instance_segment(std::uint32_t segment)
    {
        const rf::gl::GLsync sync = rf::gl::glFenceSync(k_sync_gpu_commands_complete, 0);

        if (sync == nullptr || drain_errors())
        {
            if (sync != nullptr)
            {
                rf::gl::glDeleteSync(sync);
            }

            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        instance_fences_[segment] = sync;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::execute_draws(const rf::core::CommandStream& stream)
    {
        drain_errors();
        DrawGuard guard{};

        if (!guard.begin())
        {
            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        rf::gl::glViewport(static_cast<rf::gl::GLint>(stream.viewport_x),
                           static_cast<rf::gl::GLint>(stream.viewport_y),
                           static_cast<rf::gl::GLint>(stream.viewport_width),
                           static_cast<rf::gl::GLint>(stream.viewport_height));
        rf::gl::glDisable(k_scissor_test);
        rf::gl::glDisable(k_dither);
        rf::gl::glDisable(k_depth_test);
        rf::gl::glDisable(k_cull_face);
        rf::gl::glColorMask(1, 1, 1, 1);

        rf::gl::GLint draw_buffer = 0;
        rf::gl::GLint encoding = 0;
        rf::gl::glGetIntegerv(k_draw_buffer, &draw_buffer);
        rf::gl::glGetFramebufferAttachmentParameteriv(k_draw_framebuffer,
                                                      static_cast<rf::gl::GLenum>(draw_buffer),
                                                      k_color_encoding,
                                                      &encoding);

        if (drain_errors())
        {
            guard.restore();
            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        const bool encode = encoding != static_cast<rf::gl::GLint>(k_srgb);

        if (encode)
        {
            rf::gl::glDisable(k_framebuffer_srgb);
        }
        else
        {
            rf::gl::glEnable(k_framebuffer_srgb);
        }

        if (quad_array_ == 0 || white_name_ == 0 || tile_name_ == 0)
        {
            guard.restore();
            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        rf::gl::glBindVertexArray(quad_array_);
        std::uint32_t segment = 0;
        bool wrote = false;

        if (stream.instance_count > 0)
        {
            const rf::core::EStatus uploaded =
                write_instance_segment(stream.instances, stream.instance_count, segment);

            if (uploaded != rf::core::EStatus::Ok)
            {
                guard.restore();
                drain_errors();
                return uploaded;
            }

            wrote = true;
            enable_instance_attribs();
        }

        float ambient[3] = {};
        float directional_dir[k_max_directional * 4] = {};
        float directional_color[k_max_directional * 4] = {};
        float point_pos[k_max_point * 4] = {};
        float point_color[k_max_point * 4] = {};
        float point_spot[k_max_point * 4] = {};
        std::uint32_t directional_count = 0;
        std::uint32_t point_count = 0;
        pack_lights(stream,
                    ambient,
                    directional_dir,
                    directional_color,
                    directional_count,
                    point_pos,
                    point_color,
                    point_spot,
                    point_count);

        rf::gl::glActiveTexture(k_texture0 + 2);
        rf::gl::glBindTexture(k_texture_2d, tile_name_);

        std::uint32_t bound_program = 0;
        std::uint32_t bound_albedo = 0;
        std::uint32_t bound_normal = 0;
        std::uint32_t bound_first = 0xffffffffu;

        for (std::uint32_t draw_index = 0; draw_index < stream.draw_count; ++draw_index)
        {
            const rf::core::DrawSpritesCommand& draw = stream.draws[draw_index];

            if (draw.instance_count == 0)
            {
                continue;
            }

            const PipelineSlot& program = pipelines_[draw.pipeline.index];
            const rf::core::MaterialDesc& material = stream.materials[draw.material.index];
            const rf::core::EBlendMode blend = static_cast<rf::core::EBlendMode>(program.blend);

            if (program.name != bound_program)
            {
                rf::gl::glUseProgram(program.name);
                rf::gl::glUniformMatrix4fv(program.loc_clip, 1, 0, stream.camera.clip);
                rf::gl::glUniform3fv(program.loc_ambient, 1, ambient);
                rf::gl::glUniform1i(program.loc_directional_count,
                                    static_cast<rf::gl::GLint>(directional_count));
                rf::gl::glUniform4fv(program.loc_directional_dir,
                                     k_max_directional,
                                     directional_dir);
                rf::gl::glUniform4fv(program.loc_directional_color,
                                     k_max_directional,
                                     directional_color);
                rf::gl::glUniform1i(program.loc_point_count,
                                    static_cast<rf::gl::GLint>(point_count));
                rf::gl::glUniform4fv(program.loc_point_pos, k_max_point, point_pos);
                rf::gl::glUniform4fv(program.loc_point_color, k_max_point, point_color);
                rf::gl::glUniform4fv(program.loc_point_spot, k_max_point, point_spot);
                rf::gl::glUniform1i(program.loc_tile_lights, 2);
                rf::gl::glUniform1i(program.loc_use_tiles, stream.tile_count > 0 ? 1 : 0);
                rf::gl::glUniform1i(program.loc_tiles_x,
                                    static_cast<rf::gl::GLint>(stream.tiles_x));
                rf::gl::glUniform1i(program.loc_tiles_y,
                                    static_cast<rf::gl::GLint>(stream.tiles_y));
                rf::gl::glUniform1i(program.loc_viewport_x,
                                    static_cast<rf::gl::GLint>(stream.viewport_x));
                rf::gl::glUniform1i(program.loc_viewport_y,
                                    static_cast<rf::gl::GLint>(stream.viewport_y));
                rf::gl::glUniform1i(program.loc_albedo, 0);
                rf::gl::glUniform1i(program.loc_normal, 1);
                rf::gl::glUniform1i(program.loc_premultiply,
                                    blend == rf::core::EBlendMode::Premultiplied ? 1 : 0);
                rf::gl::glUniform1i(program.loc_encode_srgb, encode ? 1 : 0);

                if (blend == rf::core::EBlendMode::Opaque)
                {
                    rf::gl::glDisable(k_blend);
                }
                else if (blend == rf::core::EBlendMode::Alpha)
                {
                    rf::gl::glEnable(k_blend);
                    rf::gl::glBlendFunc(k_src_alpha, k_one_minus_src_alpha);
                }
                else
                {
                    rf::gl::glEnable(k_blend);
                    rf::gl::glBlendFunc(k_one, k_one_minus_src_alpha);
                }

                bound_program = program.name;
            }

            rf::gl::glUniform1f(program.loc_alpha_cutoff, material.alpha_cutoff);

            const rf::gl::GLuint albedo = material.albedo.generation == 0
                                              ? white_name_
                                              : textures_[material.albedo.index].name;
            const rf::gl::GLuint normal = textures_[material.normal.index].name;

            if (albedo != bound_albedo)
            {
                rf::gl::glActiveTexture(k_texture0);
                rf::gl::glBindTexture(k_texture_2d, albedo);
                bound_albedo = albedo;
            }

            if (normal != bound_normal)
            {
                rf::gl::glActiveTexture(k_texture0 + 1);
                rf::gl::glBindTexture(k_texture_2d, normal);
                bound_normal = normal;
            }

            if (draw.first_instance != bound_first)
            {
                bind_attribs(draw.first_instance);
                bound_first = draw.first_instance;
            }

            rf::gl::glDrawArraysInstanced(k_triangle_strip,
                                          0,
                                          4,
                                          static_cast<rf::gl::GLsizei>(draw.instance_count));
        }

        if (wrote)
        {
            const rf::core::EStatus fenced = fence_instance_segment(segment);

            if (fenced != rf::core::EStatus::Ok)
            {
                guard.restore();
                drain_errors();
                return fenced;
            }
        }

        guard.restore();

        if (drain_errors())
        {
            drain_errors();
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }
} // namespace rf::gl
