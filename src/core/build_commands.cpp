#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/build_commands.hpp>
#include <rf/core/build_desc.hpp>
#include <rf/core/camera.hpp>
#include <rf/core/camera_matrices.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/material_desc.hpp>
#include <rf/core/pipeline_handle.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_instance.hpp>
#include <rf/core/sprite_key.hpp>
#include <thread>
#include <vector>

namespace
{
    using rf::core::Camera;
    using rf::core::CameraMatrices;
    using rf::core::CommandStream;
    using rf::core::DrawSpritesCommand;
    using rf::core::EBlendMode;
    using rf::core::EStatus;
    using rf::core::GpuSpriteInstance;
    using rf::core::PipelineHandle;
    using rf::core::RenderScene;
    using rf::core::SpriteInstance;
    using rf::core::SpriteKey;

    struct SpriteOrder
    {
        std::uint32_t index;
        SpriteKey key;
    };

    struct SpriteOrderStore
    {
        SpriteOrder* data;

        SpriteOrderStore()
            : data(nullptr)
        {
        }

        SpriteOrderStore(const SpriteOrderStore&) = delete;
        SpriteOrderStore& operator=(const SpriteOrderStore&) = delete;

        ~SpriteOrderStore()
        {
            std::free(data);
        }
    };

    struct InstanceStore
    {
        GpuSpriteInstance* data;

        InstanceStore()
            : data(nullptr)
        {
        }

        InstanceStore(const InstanceStore&) = delete;
        InstanceStore& operator=(const InstanceStore&) = delete;

        ~InstanceStore()
        {
            std::free(data);
        }
    };

    float canonical_float(float value)
    {
        if (value == 0.0f)
        {
            return 0.0f;
        }

        return value;
    }

    bool finite_float(float value)
    {
        return std::isfinite(value);
    }

    EStatus pipeline_index_for(EBlendMode blend, std::uint32_t& pipeline_index)
    {
        if (blend == EBlendMode::Opaque)
        {
            pipeline_index = 0;
            return EStatus::Ok;
        }

        if (blend == EBlendMode::Alpha)
        {
            pipeline_index = 1;
            return EStatus::Ok;
        }

        if (blend == EBlendMode::Premultiplied)
        {
            pipeline_index = 2;
            return EStatus::Ok;
        }

        return EStatus::InvalidArgument;
    }

    EStatus evaluate_sprite(const RenderScene& scene, const SpriteInstance& sprite, SpriteKey& key)
    {
        const float fields[] = {
            sprite.x,
            sprite.y,
            sprite.rotation,
            sprite.scale_x,
            sprite.scale_y,
            sprite.width,
            sprite.height,
            sprite.uv_rect[0],
            sprite.uv_rect[1],
            sprite.uv_rect[2],
            sprite.uv_rect[3],
            sprite.color[0],
            sprite.color[1],
            sprite.color[2],
            sprite.color[3],
        };

        for (const float value : fields)
        {
            if (!finite_float(value))
            {
                return EStatus::InvalidArgument;
            }
        }

        if (sprite.material.index >= scene.material_count || sprite.material.generation != 1u)
        {
            return EStatus::StaleHandle;
        }

        std::uint32_t pipeline_index = 0;
        const EStatus pipeline_status =
            pipeline_index_for(scene.materials[sprite.material.index].blend, pipeline_index);

        if (pipeline_status != EStatus::Ok)
        {
            return pipeline_status;
        }

        const EStatus key_status =
            rf::core::sprite_key(sprite,
                                 scene.materials[sprite.material.index].blend,
                                 pipeline_index,
                                 key);

        if (key_status != EStatus::Ok)
        {
            return key_status;
        }

        if (sprite.material.index > 65535u)
        {
            return EStatus::OutOfCapacity;
        }

        return EStatus::Ok;
    }

    EStatus validate_camera(const Camera& camera, CameraMatrices& matrices)
    {
        if (!finite_float(camera.center_x))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.center_y))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.half_extent_y))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.aspect))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.clear_r))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.clear_g))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.clear_b))
        {
            return EStatus::InvalidArgument;
        }

        if (!finite_float(camera.clear_a))
        {
            return EStatus::InvalidArgument;
        }

        const EStatus status = rf::core::camera_matrices(camera, matrices);

        if (status != EStatus::Ok)
        {
            return status;
        }

        for (const float value : matrices.clip)
        {
            if (!finite_float(value))
            {
                return EStatus::InvalidArgument;
            }
        }

        return EStatus::Ok;
    }

    void write_instance(const SpriteInstance& sprite, GpuSpriteInstance& instance)
    {
        const float sine = std::sin(sprite.rotation);
        const float cosine = std::cos(sprite.rotation);
        instance.world_xx = canonical_float(sprite.scale_x * sprite.width * cosine);
        instance.world_xy = canonical_float(-sprite.scale_y * sprite.height * sine);
        instance.world_tx = canonical_float(sprite.x);
        instance.world_yx = canonical_float(sprite.scale_x * sprite.width * sine);
        instance.world_yy = canonical_float(sprite.scale_y * sprite.height * cosine);
        instance.world_ty = canonical_float(sprite.y);
        instance.u0 = canonical_float(sprite.uv_rect[0]);
        instance.v0 = canonical_float(sprite.uv_rect[1]);
        instance.u1 = canonical_float(sprite.uv_rect[2]);
        instance.v1 = canonical_float(sprite.uv_rect[3]);
        instance.color_r = canonical_float(sprite.color[0]);
        instance.color_g = canonical_float(sprite.color[1]);
        instance.color_b = canonical_float(sprite.color[2]);
        instance.color_a = canonical_float(sprite.color[3]);
        instance.normal_scale = 1.0f;
        instance.pad0 = 0.0f;
        instance.pad1 = 0.0f;
        instance.pad2 = 0.0f;
        instance.pad3 = 0.0f;
        instance.pad4 = 0.0f;
    }

    bool instance_finite(const GpuSpriteInstance& instance)
    {
        const float fields[] = {
            instance.world_xx, instance.world_xy, instance.world_tx,     instance.world_yx,
            instance.world_yy, instance.world_ty, instance.u0,           instance.v0,
            instance.u1,       instance.v1,       instance.color_r,      instance.color_g,
            instance.color_b,  instance.color_a,  instance.normal_scale, instance.pad0,
            instance.pad1,     instance.pad2,     instance.pad3,         instance.pad4,
        };

        for (const float value : fields)
        {
            if (!finite_float(value))
            {
                return false;
            }
        }

        return true;
    }

    std::uint32_t count_batches(const SpriteOrder* order, std::uint32_t count)
    {
        std::uint32_t batches = 0;
        std::uint32_t index = 0;

        while (index < count)
        {
            const std::uint64_t hi = order[index].key.hi;
            ++batches;
            ++index;

            while (index < count && order[index].key.hi == hi)
            {
                ++index;
            }
        }

        return batches;
    }

    bool evaluated_instances_finite(const RenderScene& scene, const SpriteOrder* order)
    {
        for (std::uint32_t i = 0; i < scene.sprite_count; ++i)
        {
            GpuSpriteInstance instance{};
            write_instance(scene.sprites[order[i].index], instance);

            if (!instance_finite(instance))
            {
                return false;
            }
        }

        return true;
    }

    void write_draw(const SpriteOrder& first,
                    const SpriteInstance& sprite,
                    std::uint32_t sequence,
                    std::uint32_t first_instance,
                    std::uint32_t instance_count,
                    DrawSpritesCommand& draw)
    {
        std::uint8_t pass = 0;
        std::uint8_t layer = 0;
        std::uint16_t pipeline_index = 0;
        std::uint32_t material_index = 0;
        std::uint32_t entity_index = 0;
        std::uint32_t entity_generation = 0;
        rf::core::unpack_sprite_key(first.key,
                                    pass,
                                    layer,
                                    pipeline_index,
                                    material_index,
                                    entity_index,
                                    entity_generation);
        (void)entity_index;
        (void)entity_generation;
        draw.sort_key = rf::core::pack_sort_key(pass,
                                                layer,
                                                pipeline_index,
                                                static_cast<std::uint16_t>(material_index),
                                                static_cast<std::uint16_t>(sequence));
        draw.pipeline = PipelineHandle{pipeline_index, 1};
        draw.material = sprite.material;
        draw.first_instance = first_instance;
        draw.instance_count = instance_count;
    }

    std::uint32_t ranges_for(std::uint32_t thread_count, std::uint32_t sprite_count)
    {
        if (sprite_count == 0)
        {
            return 0;
        }

        if (thread_count < sprite_count)
        {
            return thread_count;
        }

        return sprite_count;
    }

    std::uint32_t span_begin(std::uint32_t index, std::uint32_t count, std::uint32_t ranges)
    {
        const std::uint32_t base = count / ranges;
        const std::uint32_t extra = count % ranges;

        if (index < extra)
        {
            return index * (base + 1u);
        }

        return extra * (base + 1u) + (index - extra) * base;
    }

    void fill_sprite_range(const SpriteInstance* sprites,
                           GpuSpriteInstance* slots,
                           std::uint32_t begin,
                           std::uint32_t end)
    {
        for (std::uint32_t index = begin; index < end; ++index)
        {
            write_instance(sprites[index], slots[index]);
        }
    }

    void fill_ranges(const RenderScene& scene, std::uint32_t ranges_used, GpuSpriteInstance* slots)
    {
        std::vector<std::thread> workers;
        workers.reserve(ranges_used);

        for (std::uint32_t index = 0; index < ranges_used; ++index)
        {
            const std::uint32_t begin = span_begin(index, scene.sprite_count, ranges_used);
            const std::uint32_t end = span_begin(index + 1u, scene.sprite_count, ranges_used);
            workers.emplace_back(fill_sprite_range, scene.sprites, slots, begin, end);
        }

        for (std::thread& worker : workers)
        {
            worker.join();
        }
    }

    bool ordered_scratch_finite(const GpuSpriteInstance* scratch,
                                const SpriteOrder* order,
                                std::uint32_t count)
    {
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (!instance_finite(scratch[order[i].index]))
            {
                return false;
            }
        }

        return true;
    }

    EStatus allocate_instances(InstanceStore& store, std::uint32_t count)
    {
        constexpr std::size_t instance_bytes = sizeof(GpuSpriteInstance);

        // A 32-bit size_t cannot hold every sprite count times the record size.
        if constexpr (std::numeric_limits<std::uint32_t>::max() >
                      (std::numeric_limits<std::size_t>::max() / instance_bytes))
        {
            if (count > (std::numeric_limits<std::size_t>::max() / instance_bytes))
            {
                return EStatus::OutOfMemory;
            }
        }

        store.data = static_cast<GpuSpriteInstance*>(
            std::malloc(instance_bytes * static_cast<std::size_t>(count)));

        if (store.data == nullptr)
        {
            return EStatus::OutOfMemory;
        }

        return EStatus::Ok;
    }

    void write_stream(const RenderScene& scene,
                      const CameraMatrices& matrices,
                      const SpriteOrder* order,
                      const GpuSpriteInstance* scratch,
                      std::uint32_t batch_count,
                      std::uint32_t ranges_used,
                      CommandStream& out)
    {
        std::uint32_t cursor = 0;
        std::uint32_t instance_cursor = 0;
        std::uint32_t draw_index = 0;

        while (cursor < scene.sprite_count)
        {
            const std::uint64_t hi = order[cursor].key.hi;
            const std::uint32_t run_begin = cursor;
            ++cursor;

            while (cursor < scene.sprite_count && order[cursor].key.hi == hi)
            {
                ++cursor;
            }

            const std::uint32_t run_count = cursor - run_begin;

            for (std::uint32_t i = 0; i < run_count; ++i)
            {
                const std::uint32_t source = order[run_begin + i].index;

                if (scratch == nullptr)
                {
                    write_instance(scene.sprites[source], out.instances[instance_cursor + i]);
                }
                else
                {
                    out.instances[instance_cursor + i] = scratch[source];
                }
            }

            write_draw(order[run_begin],
                       scene.sprites[order[run_begin].index],
                       draw_index,
                       instance_cursor,
                       run_count,
                       out.draws[draw_index]);
            instance_cursor += run_count;
            ++draw_index;
        }

        out.clear_r = canonical_float(scene.camera.clear_r);
        out.clear_g = canonical_float(scene.camera.clear_g);
        out.clear_b = canonical_float(scene.camera.clear_b);
        out.clear_a = canonical_float(scene.camera.clear_a);

        for (std::uint32_t i = 0; i < 16; ++i)
        {
            out.camera.clip[i] = canonical_float(matrices.clip[i]);
        }

        out.draw_count = batch_count;
        out.instance_count = scene.sprite_count;
        out.viewport_x = scene.camera.viewport_x;
        out.viewport_y = scene.camera.viewport_y;
        out.viewport_width = scene.camera.viewport_width;
        out.viewport_height = scene.camera.viewport_height;
        out.stats.sprite_count = scene.sprite_count;
        out.stats.batch_count = batch_count;
        out.stats.clipped_lights = 0;
        out.stats.ranges_used = ranges_used;
    }
} // namespace

namespace rf::core
{
    EStatus build_commands(const RenderScene& scene, const BuildDesc& desc, CommandStream& out)
    {
        if (desc.thread_count == 0)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.sprite_count > scene.sprite_capacity)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.sprite_count > 0 && scene.sprites == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.material_count > scene.material_capacity)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.material_count > 0 && scene.materials == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < scene.sprite_count; ++i)
        {
            SpriteKey ignored{};
            const EStatus status = evaluate_sprite(scene, scene.sprites[i], ignored);

            if (status != EStatus::Ok)
            {
                return status;
            }
        }

        CameraMatrices matrices{};
        const EStatus camera_status = validate_camera(scene.camera, matrices);

        if (camera_status != EStatus::Ok)
        {
            return camera_status;
        }

        if (scene.sprite_count > out.instance_capacity)
        {
            return EStatus::OutOfCapacity;
        }

        if (scene.sprite_count > 0 && out.instances == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        SpriteOrderStore store;
        InstanceStore instances;
        const std::uint32_t ranges_used = ranges_for(desc.thread_count, scene.sprite_count);

        if (scene.sprite_count > 0)
        {
            constexpr std::size_t order_bytes = sizeof(SpriteOrder);

            // A 32-bit size_t cannot hold every sprite count times the record size.
            if constexpr (std::numeric_limits<std::uint32_t>::max() >
                          (std::numeric_limits<std::size_t>::max() / order_bytes))
            {
                if (scene.sprite_count > (std::numeric_limits<std::size_t>::max() / order_bytes))
                {
                    return EStatus::OutOfMemory;
                }
            }

            store.data = static_cast<SpriteOrder*>(
                std::malloc(order_bytes * static_cast<std::size_t>(scene.sprite_count)));

            if (store.data == nullptr)
            {
                return EStatus::OutOfMemory;
            }

            for (std::uint32_t i = 0; i < scene.sprite_count; ++i)
            {
                store.data[i].index = i;
                const EStatus status = evaluate_sprite(scene, scene.sprites[i], store.data[i].key);

                if (status != EStatus::Ok)
                {
                    return status;
                }
            }

            if (desc.thread_count > 1)
            {
                const EStatus allocated = allocate_instances(instances, scene.sprite_count);

                if (allocated != EStatus::Ok)
                {
                    return allocated;
                }

                fill_ranges(scene, ranges_used, instances.data);
            }

            std::stable_sort(store.data,
                             store.data + scene.sprite_count,
                             [](const SpriteOrder& left, const SpriteOrder& right)
                             {
                                 return left.key < right.key;
                             });
        }

        const std::uint32_t batch_count = count_batches(store.data, scene.sprite_count);

        if (batch_count > 65536u)
        {
            return EStatus::OutOfCapacity;
        }

        if (batch_count > out.draw_capacity)
        {
            return EStatus::OutOfCapacity;
        }

        if (batch_count > 0 && out.draws == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (instances.data != nullptr)
        {
            if (!ordered_scratch_finite(instances.data, store.data, scene.sprite_count))
            {
                return EStatus::InvalidArgument;
            }
        }
        else if (scene.sprite_count > 0 && !evaluated_instances_finite(scene, store.data))
        {
            return EStatus::InvalidArgument;
        }

        write_stream(scene, matrices, store.data, instances.data, batch_count, ranges_used, out);
        return EStatus::Ok;
    }
} // namespace rf::core
