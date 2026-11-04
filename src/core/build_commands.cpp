#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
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

    struct CachedBlock
    {
        void* data = nullptr;
        std::size_t bytes = 0;

        CachedBlock() = default;
        CachedBlock(const CachedBlock&) = delete;
        CachedBlock& operator=(const CachedBlock&) = delete;

        ~CachedBlock()
        {
            std::free(data);
        }

        void* ensure(std::size_t need)
        {
            if (need <= bytes)
            {
                return data;
            }

            void* grown = std::malloc(need);

            if (grown == nullptr)
            {
                return nullptr;
            }

            std::free(data);
            data = grown;
            bytes = need;
            return data;
        }
    };

    struct ThreadBlocks
    {
        CachedBlock orders;
        CachedBlock instances;
        CachedBlock sorted;
    };

    ThreadBlocks& thread_blocks()
    {
        static thread_local ThreadBlocks blocks;
        return blocks;
    }

    struct SpriteOrderStore
    {
        SpriteOrder* data = nullptr;
    };

    struct InstanceStore
    {
        GpuSpriteInstance* data = nullptr;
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
        const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
        return (bits & 0x7f800000u) != 0x7f800000u;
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

    struct FillJob
    {
        const SpriteInstance* sprites;
        const SpriteOrder* order;
        GpuSpriteInstance* slots;
        std::uint32_t begin;
        std::uint32_t end;
        bool finite;
    };

    void run_fill_job(FillJob* job)
    {
        for (std::uint32_t index = job->begin; index < job->end; ++index)
        {
            write_instance(job->sprites[job->order[index].index], job->slots[index]);

            if (!instance_finite(job->slots[index]))
            {
                job->finite = false;
                return;
            }
        }

        job->finite = true;
    }

    bool fill_sorted(const RenderScene& scene,
                     const SpriteOrder* order,
                     GpuSpriteInstance* slots,
                     std::uint32_t ranges)
    {
        if (ranges <= 1u)
        {
            FillJob job{scene.sprites, order, slots, 0, scene.sprite_count, true};
            run_fill_job(&job);
            return job.finite;
        }

        std::vector<FillJob> jobs(ranges);
        std::vector<std::thread> workers;
        workers.reserve(ranges);

        for (std::uint32_t index = 0; index < ranges; ++index)
        {
            jobs[index].sprites = scene.sprites;
            jobs[index].order = order;
            jobs[index].slots = slots;
            jobs[index].begin = span_begin(index, scene.sprite_count, ranges);
            jobs[index].end = span_begin(index + 1u, scene.sprite_count, ranges);
            jobs[index].finite = true;
            workers.emplace_back(run_fill_job, &jobs[index]);
        }

        for (std::thread& worker : workers)
        {
            worker.join();
        }

        for (const FillJob& job : jobs)
        {
            if (!job.finite)
            {
                return false;
            }
        }

        return true;
    }

    enum class EKeyOrder : std::uint8_t
    {
        Counted = 0,
        UseStable,
        OutOfMemory,
    };

    EKeyOrder counting_sort_keys(SpriteOrder* order, std::uint32_t count)
    {
        const std::uint64_t pass_layer_pipeline = order[0].key.hi >> 32;
        std::uint32_t max_material = static_cast<std::uint32_t>(order[0].key.hi);

        for (std::uint32_t index = 1; index < count; ++index)
        {
            if (order[index].key.lo < order[index - 1].key.lo)
            {
                return EKeyOrder::UseStable;
            }

            if ((order[index].key.hi >> 32) != pass_layer_pipeline)
            {
                return EKeyOrder::UseStable;
            }

            const std::uint32_t material = static_cast<std::uint32_t>(order[index].key.hi);

            if (material > max_material)
            {
                max_material = material;
            }
        }

        if (max_material >= 256u)
        {
            return EKeyOrder::UseStable;
        }

        std::uint32_t histogram[256] = {};

        for (std::uint32_t index = 0; index < count; ++index)
        {
            ++histogram[static_cast<std::uint32_t>(order[index].key.hi)];
        }

        std::uint32_t sum = 0;

        for (std::uint32_t bin = 0; bin <= max_material; ++bin)
        {
            const std::uint32_t bin_count = histogram[bin];
            histogram[bin] = sum;
            sum += bin_count;
        }

        SpriteOrder* sorted = static_cast<SpriteOrder*>(
            thread_blocks().sorted.ensure(sizeof(SpriteOrder) * static_cast<std::size_t>(count)));

        if (sorted == nullptr)
        {
            return EKeyOrder::OutOfMemory;
        }

        for (std::uint32_t index = 0; index < count; ++index)
        {
            const std::uint32_t bin = static_cast<std::uint32_t>(order[index].key.hi);
            sorted[histogram[bin]++] = order[index];
        }

        std::memcpy(order, sorted, sizeof(SpriteOrder) * static_cast<std::size_t>(count));
        return EKeyOrder::Counted;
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
            thread_blocks().instances.ensure(instance_bytes * static_cast<std::size_t>(count)));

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
        if (scene.sprite_count > 0)
        {
            std::memcpy(out.instances,
                        scratch,
                        sizeof(GpuSpriteInstance) * static_cast<std::size_t>(scene.sprite_count));
        }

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

        SpriteOrderStore store;
        bool sort_oom = false;

        if (scene.sprite_count > 0)
        {
            constexpr std::size_t order_bytes = sizeof(SpriteOrder);
            bool too_big = false;

            // A 32-bit size_t cannot hold every sprite count times the record size.
            if constexpr (std::numeric_limits<std::uint32_t>::max() >
                          (std::numeric_limits<std::size_t>::max() / order_bytes))
            {
                too_big =
                    scene.sprite_count > (std::numeric_limits<std::size_t>::max() / order_bytes);
            }

            if (!too_big)
            {
                store.data = static_cast<SpriteOrder*>(thread_blocks().orders.ensure(
                    order_bytes * static_cast<std::size_t>(scene.sprite_count)));
            }

            sort_oom = store.data == nullptr;
        }

        for (std::uint32_t i = 0; i < scene.sprite_count; ++i)
        {
            SpriteKey key{};
            const EStatus status = evaluate_sprite(scene, scene.sprites[i], key);

            if (status != EStatus::Ok)
            {
                return status;
            }

            if (store.data != nullptr)
            {
                store.data[i].index = i;
                store.data[i].key = key;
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

        if (sort_oom)
        {
            return EStatus::OutOfMemory;
        }

        InstanceStore instances;
        const std::uint32_t ranges_used = ranges_for(desc.thread_count, scene.sprite_count);

        if (scene.sprite_count > 0)
        {
            const EStatus allocated = allocate_instances(instances, scene.sprite_count);

            if (allocated != EStatus::Ok)
            {
                return allocated;
            }
        }

        if (scene.sprite_count > 1u)
        {
            const EKeyOrder ordered = counting_sort_keys(store.data, scene.sprite_count);

            if (ordered == EKeyOrder::OutOfMemory)
            {
                return EStatus::OutOfMemory;
            }

            if (ordered == EKeyOrder::UseStable)
            {
                std::stable_sort(store.data,
                                 store.data + scene.sprite_count,
                                 [](const SpriteOrder& left, const SpriteOrder& right)
                                 {
                                     return left.key < right.key;
                                 });
            }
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

        if (scene.sprite_count > 0 && !fill_sorted(scene, store.data, instances.data, ranges_used))
        {
            return EStatus::InvalidArgument;
        }

        write_stream(scene, matrices, store.data, instances.data, batch_count, ranges_used, out);
        return EStatus::Ok;
    }
} // namespace rf::core
