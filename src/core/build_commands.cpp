#include <algorithm>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <numbers>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/ELightType.hpp>
#include <rf/core/build_commands.hpp>
#include <rf/core/build_desc.hpp>
#include <rf/core/camera.hpp>
#include <rf/core/camera_matrices.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/light.hpp>
#include <rf/core/light_tile.hpp>
#include <rf/core/material_desc.hpp>
#include <rf/core/pipeline_handle.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_batch_key.hpp>
#include <rf/core/sprite_color.hpp>
#include <rf/core/sprite_instance.hpp>
#include <rf/core/sprite_key.hpp>
#include <rf/core/sprite_position.hpp>
#include <rf/core/sprite_rotation.hpp>
#include <rf/core/sprite_size.hpp>
#include <rf/core/sprite_uv.hpp>
#include <thread>
#include <vector>

namespace
{
    using rf::core::Camera;
    using rf::core::CameraMatrices;
    using rf::core::CommandStream;
    using rf::core::DrawSpritesCommand;
    using rf::core::EBlendMode;
    using rf::core::ELightType;
    using rf::core::EStatus;
    using rf::core::GpuSpriteInstance;
    using rf::core::k_max_directional_lights;
    using rf::core::k_max_lights;
    using rf::core::k_max_lights_per_tile;
    using rf::core::k_tile_size;
    using rf::core::Light;
    using rf::core::LightTile;
    using rf::core::PipelineHandle;
    using rf::core::RenderScene;
    using rf::core::SpriteKey;

    struct HotSprite
    {
        float x = 0.0f;
        float y = 0.0f;
        float rotation = 0.0f;
        float cos_angle = 0.0f;
        float sin_angle = 0.0f;
        float scale_x = 0.0f;
        float scale_y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        float uv_rect[4]{};
        float color[4]{};
        std::uint32_t layer = 0;
        rf::core::MaterialHandle material{};
        std::uint32_t entity_index = 0;
        std::uint32_t entity_generation = 0;
    };

    HotSprite load_hot(const RenderScene& scene, std::uint32_t index)
    {
        const rf::core::SpritePosition& position = scene.positions[index];
        const rf::core::SpriteSize& size = scene.sizes[index];
        const rf::core::SpriteRotation& rotation = scene.rotations[index];
        const rf::core::SpriteUv& uv = scene.uvs[index];
        const rf::core::SpriteColor& color = scene.colors[index];
        const rf::core::SpriteBatchKey& key = scene.batch_keys[index];
        HotSprite sprite{};
        sprite.x = position.x;
        sprite.y = position.y;
        sprite.rotation = rotation.angle;
        sprite.cos_angle = rotation.cos_angle;
        sprite.sin_angle = rotation.sin_angle;
        sprite.scale_x = size.scale_x;
        sprite.scale_y = size.scale_y;
        sprite.width = size.width;
        sprite.height = size.height;
        sprite.uv_rect[0] = uv.u0;
        sprite.uv_rect[1] = uv.v0;
        sprite.uv_rect[2] = uv.u1;
        sprite.uv_rect[3] = uv.v1;
        sprite.color[0] = color.r;
        sprite.color[1] = color.g;
        sprite.color[2] = color.b;
        sprite.color[3] = color.a;
        sprite.layer = key.layer;
        sprite.material = rf::core::MaterialHandle{key.material_index, key.material_generation};
        sprite.entity_index = key.entity_index;
        sprite.entity_generation = key.entity_generation;
        return sprite;
    }

    EStatus require_columns(const RenderScene& scene)
    {
        if (scene.sprite_count == 0u)
        {
            return EStatus::Ok;
        }

        if (scene.positions == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.sizes == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.rotations == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.uvs == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.colors == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.batch_keys == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        return EStatus::Ok;
    }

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
        CachedBlock span_counts;
        CachedBlock group_hist;
    };

    ThreadBlocks& thread_blocks()
    {
        static thread_local ThreadBlocks blocks;
        return blocks;
    }

    struct PoolSync
    {
        std::mutex mutex;
        std::condition_variable wake;
        std::condition_variable ready_cv;
        std::condition_variable done_cv;
        void (*fn)(void*, std::uint32_t) = nullptr;
        void* ctx = nullptr;
        std::uint32_t epoch = 0;
        std::uint32_t live = 0;
        std::uint32_t finished = 0;
        std::uint32_t ready = 0;
        bool stop = false;
    };

    struct WorkerPool
    {
        std::vector<std::thread> threads;
        PoolSync sync;

        ~WorkerPool()
        {
            {
                std::lock_guard<std::mutex> lock(sync.mutex);
                sync.stop = true;
                ++sync.epoch;
            }

            sync.wake.notify_all();

            for (std::thread& thread : threads)
            {
                if (thread.joinable())
                {
                    thread.join();
                }
            }
        }

        void loop(std::uint32_t index)
        {
            {
                std::lock_guard<std::mutex> lock(sync.mutex);
                ++sync.ready;
            }

            sync.ready_cv.notify_all();
            std::uint32_t seen = 0;

            for (;;)
            {
                void (*fn)(void*, std::uint32_t) = nullptr;
                void* ctx = nullptr;
                bool participate = false;

                {
                    std::unique_lock<std::mutex> lock(sync.mutex);
                    sync.wake.wait(lock,
                                   [&]()
                                   {
                                       return sync.stop || sync.epoch != seen;
                                   });

                    if (sync.stop)
                    {
                        return;
                    }

                    seen = sync.epoch;
                    participate = index < sync.live;

                    if (participate)
                    {
                        fn = sync.fn;
                        ctx = sync.ctx;
                    }
                }

                if (participate)
                {
                    fn(ctx, index);
                }

                if (participate)
                {
                    std::lock_guard<std::mutex> lock(sync.mutex);
                    ++sync.finished;

                    if (sync.finished == sync.live)
                    {
                        sync.done_cv.notify_one();
                    }
                }
            }
        }

        void ensure(std::uint32_t background)
        {
            while (threads.size() < background)
            {
                const std::uint32_t index = static_cast<std::uint32_t>(threads.size()) + 1u;
                threads.emplace_back(
                    [this, index]()
                    {
                        loop(index);
                    });
            }

            std::unique_lock<std::mutex> lock(sync.mutex);
            sync.ready_cv.wait(lock,
                               [&]()
                               {
                                   return sync.ready >= threads.size();
                               });
        }

        void run(std::uint32_t workers, void (*fn)(void*, std::uint32_t), void* ctx)
        {
            if (workers <= 1u)
            {
                fn(ctx, 0u);
                return;
            }

            ensure(workers - 1u);

            {
                std::lock_guard<std::mutex> lock(sync.mutex);
                sync.fn = fn;
                sync.ctx = ctx;
                sync.live = workers;
                sync.finished = 0;
                ++sync.epoch;
            }

            sync.wake.notify_all();
            fn(ctx, 0u);

            std::unique_lock<std::mutex> lock(sync.mutex);
            ++sync.finished;
            sync.done_cv.wait(lock,
                              [&]()
                              {
                                  return sync.finished == sync.live;
                              });
        }
    };

    WorkerPool& worker_pool()
    {
        static thread_local WorkerPool pool;
        return pool;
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

    EStatus evaluate_sprite(const RenderScene& scene, const HotSprite& sprite, SpriteKey& key)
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

        rf::core::SpriteInstance packed{};
        packed.layer = sprite.layer;
        packed.material = sprite.material;
        packed.entity_index = sprite.entity_index;
        packed.entity_generation = sprite.entity_generation;
        const EStatus key_status =
            rf::core::sprite_key(packed,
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
                    const HotSprite& sprite,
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
        const RenderScene* scene;
        const SpriteOrder* order;
        GpuSpriteInstance* slots;
        std::uint32_t begin;
        std::uint32_t end;
        bool finite;
    };

    void write_axis_at(const RenderScene& scene, std::uint32_t index, GpuSpriteInstance& instance);

    void run_fill_job(FillJob* job)
    {
        for (std::uint32_t index = job->begin; index < job->end; ++index)
        {
            write_axis_at(*job->scene, job->order[index].index, job->slots[index]);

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
            FillJob job{&scene, order, slots, 0, scene.sprite_count, true};
            run_fill_job(&job);
            return job.finite;
        }

        std::vector<FillJob> jobs(ranges);
        std::vector<std::thread> workers;
        workers.reserve(ranges);

        for (std::uint32_t index = 0; index < ranges; ++index)
        {
            jobs[index].scene = &scene;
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

    struct LightGrid
    {
        std::uint32_t tiles_x;
        std::uint32_t tiles_y;
        bool active;
    };

    std::uint32_t tile_axis(std::uint32_t extent)
    {
        const std::uint32_t whole = extent / k_tile_size;

        if (extent % k_tile_size == 0)
        {
            return whole;
        }

        return whole + 1;
    }

    EStatus validate_light(const Light& light, std::uint32_t& ambient, std::uint32_t& directional)
    {
        const ELightType type = light.type;

        if (type != ELightType::Ambient && type != ELightType::Directional &&
            type != ELightType::Point && type != ELightType::Spot)
        {
            return EStatus::InvalidArgument;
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
            if (!finite_float(value))
            {
                return EStatus::InvalidArgument;
            }
        }

        if (!finite_float(light.color_r * light.intensity) ||
            !finite_float(light.color_g * light.intensity) ||
            !finite_float(light.color_b * light.intensity))
        {
            return EStatus::InvalidArgument;
        }

        if (type == ELightType::Directional || type == ELightType::Spot)
        {
            if (light.direction_x * light.direction_x + light.direction_y * light.direction_y ==
                0.0f)
            {
                return EStatus::InvalidArgument;
            }
        }

        if (type == ELightType::Point || type == ELightType::Spot)
        {
            if (!(light.range > 0.0f))
            {
                return EStatus::InvalidArgument;
            }
        }

        if (type == ELightType::Spot)
        {
            if (light.inner_angle < 0.0f || light.outer_angle < light.inner_angle)
            {
                return EStatus::InvalidArgument;
            }
        }

        if (type == ELightType::Ambient)
        {
            ++ambient;

            if (ambient > 1)
            {
                return EStatus::InvalidArgument;
            }
        }
        else if (type == ELightType::Directional)
        {
            ++directional;

            if (directional > k_max_directional_lights)
            {
                return EStatus::OutOfCapacity;
            }
        }

        return EStatus::Ok;
    }

    EStatus prepare_light_grid(const RenderScene& scene, const CommandStream& out, LightGrid& grid)
    {
        grid.tiles_x = 0;
        grid.tiles_y = 0;
        grid.active = false;

        if (scene.light_count > scene.light_capacity)
        {
            return EStatus::InvalidArgument;
        }

        if (scene.light_count > k_max_lights)
        {
            return EStatus::OutOfCapacity;
        }

        if (scene.light_count > 0 && scene.lights == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        std::uint32_t ambient = 0;
        std::uint32_t directional = 0;
        bool points = false;

        for (std::uint32_t i = 0; i < scene.light_count; ++i)
        {
            const EStatus status = validate_light(scene.lights[i], ambient, directional);

            if (status != EStatus::Ok)
            {
                return status;
            }

            const ELightType type = scene.lights[i].type;

            if (type == ELightType::Point || type == ELightType::Spot)
            {
                points = true;
            }
        }

        if (!points)
        {
            return EStatus::Ok;
        }

        grid.tiles_x = tile_axis(scene.camera.viewport_width);
        grid.tiles_y = tile_axis(scene.camera.viewport_height);

        if (grid.tiles_y > (std::numeric_limits<std::uint32_t>::max() / grid.tiles_x))
        {
            return EStatus::OutOfCapacity;
        }

        const std::uint32_t tile_count = grid.tiles_x * grid.tiles_y;

        if (tile_count > out.tile_capacity)
        {
            return EStatus::OutOfCapacity;
        }

        if (out.tiles == nullptr)
        {
            return EStatus::InvalidArgument;
        }

        grid.active = true;
        return EStatus::Ok;
    }

    struct WorldBox
    {
        float min_x;
        float min_y;
        float max_x;
        float max_y;
    };

    float window_to_world(float window, float origin, float extent, float center, float half)
    {
        const float clip = ((window - origin) / extent) * 2.0f - 1.0f;
        return center + clip * half;
    }

    WorldBox tile_box(const Camera& camera, std::uint32_t tx, std::uint32_t ty)
    {
        const float half_x = camera.half_extent_y * camera.aspect;
        const float origin_x = static_cast<float>(camera.viewport_x);
        const float origin_y = static_cast<float>(camera.viewport_y);
        const float extent_x = static_cast<float>(camera.viewport_width);
        const float extent_y = static_cast<float>(camera.viewport_height);
        const float x0 = origin_x + static_cast<float>(tx) * static_cast<float>(k_tile_size);
        const float y0 = origin_y + static_cast<float>(ty) * static_cast<float>(k_tile_size);
        const std::uint64_t x1_local = std::min(static_cast<std::uint64_t>(tx + 1) * k_tile_size,
                                                static_cast<std::uint64_t>(camera.viewport_width));
        const std::uint64_t y1_local = std::min(static_cast<std::uint64_t>(ty + 1) * k_tile_size,
                                                static_cast<std::uint64_t>(camera.viewport_height));
        const float x1 = origin_x + static_cast<float>(x1_local);
        const float y1 = origin_y + static_cast<float>(y1_local);
        const float world_x0 = window_to_world(x0, origin_x, extent_x, camera.center_x, half_x);
        const float world_x1 = window_to_world(x1, origin_x, extent_x, camera.center_x, half_x);
        const float world_y0 =
            window_to_world(y0, origin_y, extent_y, camera.center_y, camera.half_extent_y);
        const float world_y1 =
            window_to_world(y1, origin_y, extent_y, camera.center_y, camera.half_extent_y);
        WorldBox box{};
        box.min_x = std::min(world_x0, world_x1);
        box.max_x = std::max(world_x0, world_x1);
        box.min_y = std::min(world_y0, world_y1);
        box.max_y = std::max(world_y0, world_y1);
        return box;
    }

    bool disk_hits(float px, float py, float range, const WorldBox& box)
    {
        float dx = 0.0f;

        if (px < box.min_x)
        {
            dx = box.min_x - px;
        }
        else if (px > box.max_x)
        {
            dx = px - box.max_x;
        }

        float dy = 0.0f;

        if (py < box.min_y)
        {
            dy = box.min_y - py;
        }
        else if (py > box.max_y)
        {
            dy = py - box.max_y;
        }

        return dx * dx + dy * dy <= range * range;
    }

    bool point_in_cone(float px, float py, float lx, float ly, float ax, float ay, float cos_outer)
    {
        const float vx = px - lx;
        const float vy = py - ly;
        const float len2 = vx * vx + vy * vy;

        if (len2 == 0.0f)
        {
            return true;
        }

        const float along = vx * ax + vy * ay;

        if (cos_outer >= 0.0f)
        {
            return along >= 0.0f && along * along >= len2 * cos_outer * cos_outer;
        }

        return along >= 0.0f || along * along <= len2 * cos_outer * cos_outer;
    }

    bool ray_hits_box(float ox, float oy, float dx, float dy, const WorldBox& box)
    {
        float tmin = 0.0f;
        float tmax = std::numeric_limits<float>::infinity();
        const float origin[2] = {ox, oy};
        const float direction[2] = {dx, dy};
        const float mins[2] = {box.min_x, box.min_y};
        const float maxs[2] = {box.max_x, box.max_y};

        for (int axis = 0; axis < 2; ++axis)
        {
            if (direction[axis] == 0.0f)
            {
                if (origin[axis] < mins[axis] || origin[axis] > maxs[axis])
                {
                    return false;
                }

                continue;
            }

            float t1 = (mins[axis] - origin[axis]) / direction[axis];
            float t2 = (maxs[axis] - origin[axis]) / direction[axis];

            if (t1 > t2)
            {
                const float swap = t1;
                t1 = t2;
                t2 = swap;
            }

            if (t1 > tmin)
            {
                tmin = t1;
            }

            if (t2 < tmax)
            {
                tmax = t2;
            }

            if (tmin > tmax)
            {
                return false;
            }
        }

        return tmax >= 0.0f;
    }

    bool cone_hits(const Light& light, const WorldBox& box)
    {
        if (light.outer_angle >= std::numbers::pi_v<float>)
        {
            return true;
        }

        const float len2 =
            light.direction_x * light.direction_x + light.direction_y * light.direction_y;
        const float inv = 1.0f / std::sqrt(len2);
        const float ax = light.direction_x * inv;
        const float ay = light.direction_y * inv;

        if (light.position_x >= box.min_x && light.position_x <= box.max_x &&
            light.position_y >= box.min_y && light.position_y <= box.max_y)
        {
            return true;
        }

        float sine = 0.0f;
        float cosine = 0.0f;
        rf::core::deterministic_sincos(light.outer_angle, sine, cosine);
        const float corners_x[4] = {box.min_x, box.max_x, box.min_x, box.max_x};
        const float corners_y[4] = {box.min_y, box.min_y, box.max_y, box.max_y};

        for (int corner = 0; corner < 4; ++corner)
        {
            if (point_in_cone(corners_x[corner],
                              corners_y[corner],
                              light.position_x,
                              light.position_y,
                              ax,
                              ay,
                              cosine))
            {
                return true;
            }
        }

        const float left_x = ax * cosine - ay * sine;
        const float left_y = ax * sine + ay * cosine;
        const float right_x = ax * cosine + ay * sine;
        const float right_y = -ax * sine + ay * cosine;
        return ray_hits_box(light.position_x, light.position_y, left_x, left_y, box) ||
               ray_hits_box(light.position_x, light.position_y, right_x, right_y, box);
    }

    bool light_overlaps(const Light& light, const WorldBox& box)
    {
        if (!disk_hits(light.position_x, light.position_y, light.range, box))
        {
            return false;
        }

        if (light.type != ELightType::Spot)
        {
            return true;
        }

        return cone_hits(light, box);
    }

    struct LightRank
    {
        std::uint32_t index;
        float intensity;
        std::uint32_t tie;
    };

    bool brighter_light(const LightRank& left, const LightRank& right)
    {
        if (left.intensity != right.intensity)
        {
            return left.intensity > right.intensity;
        }

        if (left.tie != right.tie)
        {
            return left.tie < right.tie;
        }

        return left.index < right.index;
    }

    std::uint32_t fill_light_tiles(const RenderScene& scene,
                                   const LightGrid& grid,
                                   CommandStream& out)
    {
        std::uint32_t order[k_max_lights];
        std::uint32_t order_count = 0;

        for (std::uint32_t i = 0; i < scene.light_count; ++i)
        {
            const ELightType type = scene.lights[i].type;

            if (type == ELightType::Point || type == ELightType::Spot)
            {
                order[order_count] = i;
                ++order_count;
            }
        }

        std::stable_sort(order,
                         order + order_count,
                         [&](std::uint32_t left, std::uint32_t right)
                         {
                             const Light& a = scene.lights[left];
                             const Light& b = scene.lights[right];

                             if (a.tie != b.tie)
                             {
                                 return a.tie < b.tie;
                             }

                             return left < right;
                         });

        std::uint32_t overlap_n[k_max_lights] = {};
        std::uint32_t kept_n[k_max_lights] = {};
        const std::uint32_t tile_count = grid.tiles_x * grid.tiles_y;

        for (std::uint32_t ty = 0; ty < grid.tiles_y; ++ty)
        {
            for (std::uint32_t tx = 0; tx < grid.tiles_x; ++tx)
            {
                const WorldBox box = tile_box(scene.camera, tx, ty);
                LightRank ranks[k_max_lights];
                std::uint32_t rank_count = 0;

                for (std::uint32_t n = 0; n < order_count; ++n)
                {
                    const std::uint32_t index = order[n];

                    if (!light_overlaps(scene.lights[index], box))
                    {
                        continue;
                    }

                    ++overlap_n[index];
                    ranks[rank_count].index = index;
                    ranks[rank_count].intensity = scene.lights[index].intensity;
                    ranks[rank_count].tie = scene.lights[index].tie;
                    ++rank_count;
                }

                std::stable_sort(ranks, ranks + rank_count, brighter_light);
                const std::uint32_t kept =
                    rank_count < k_max_lights_per_tile ? rank_count : k_max_lights_per_tile;
                std::uint32_t indices[k_max_lights_per_tile] = {};

                for (std::uint32_t slot = 0; slot < kept; ++slot)
                {
                    indices[slot] = ranks[slot].index;
                    ++kept_n[ranks[slot].index];
                }

                std::stable_sort(indices, indices + kept);
                LightTile tile{};
                tile.count = kept;

                for (std::uint32_t slot = 0; slot < kept; ++slot)
                {
                    tile.indices[slot] = indices[slot];
                }

                out.tiles[ty * grid.tiles_x + tx] = tile;
            }
        }

        std::uint32_t clipped = 0;

        for (std::uint32_t i = 0; i < scene.light_count; ++i)
        {
            if (overlap_n[i] > 0 && kept_n[i] < overlap_n[i])
            {
                ++clipped;
            }
        }

        out.tiles_x = grid.tiles_x;
        out.tiles_y = grid.tiles_y;
        out.tile_count = tile_count;
        return clipped;
    }

    void write_frame(const RenderScene& scene,
                     const CameraMatrices& matrices,
                     std::uint32_t batch_count,
                     std::uint32_t ranges_used,
                     const LightGrid& grid,
                     CommandStream& out)
    {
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
        out.lights = scene.lights;
        out.light_count = scene.light_count;
        out.stats.sprite_count = scene.sprite_count;
        out.stats.batch_count = batch_count;
        out.stats.ranges_used = ranges_used;

        if (grid.active)
        {
            out.stats.clipped_lights = fill_light_tiles(scene, grid, out);
        }
        else
        {
            out.tiles_x = 0;
            out.tiles_y = 0;
            out.tile_count = 0;
            out.stats.clipped_lights = 0;
        }
    }

    struct AxisBins
    {
        std::uint32_t count[256];
        std::uint32_t first[256];
        std::uint32_t max_material;
        std::uint32_t batches;
        std::uint64_t group;
        std::uint64_t prev_lo;
        bool eligible;
        bool bad_product;
        bool started;
    };

    void note_axis(AxisBins& bins,
                   std::uint32_t index,
                   const HotSprite& sprite,
                   const SpriteKey& key)
    {
        if (sprite.rotation != 0.0f)
        {
            bins.eligible = false;
        }
        else if (!finite_float(sprite.scale_x * sprite.width) ||
                 !finite_float(sprite.scale_y * sprite.height))
        {
            bins.bad_product = true;
        }

        if (!bins.eligible)
        {
            return;
        }

        const std::uint32_t material = static_cast<std::uint32_t>(key.hi);

        if (material >= 256u)
        {
            bins.eligible = false;
            return;
        }

        if (!bins.started)
        {
            bins.group = key.hi >> 32;
            bins.started = true;
        }
        else if ((key.hi >> 32) != bins.group || key.lo < bins.prev_lo)
        {
            bins.eligible = false;
            return;
        }

        if (bins.count[material] == 0u)
        {
            bins.first[material] = index;
            ++bins.batches;
        }

        ++bins.count[material];

        if (material > bins.max_material)
        {
            bins.max_material = material;
        }

        bins.prev_lo = key.lo;
    }

    struct ScatterJob
    {
        const RenderScene* scene;
        GpuSpriteInstance* dest;
        std::uint32_t* cursor;
        std::uint32_t begin;
        std::uint32_t end;
    };

    void write_axis_at(const RenderScene& scene, std::uint32_t index, GpuSpriteInstance& instance)
    {
        const rf::core::SpritePosition& position = scene.positions[index];
        const rf::core::SpriteSize& size = scene.sizes[index];
        const rf::core::SpriteRotation& rotation = scene.rotations[index];
        const rf::core::SpriteUv& uv = scene.uvs[index];
        const rf::core::SpriteColor& color = scene.colors[index];
        instance.world_xx = canonical_float(size.scale_x * size.width * rotation.cos_angle);
        instance.world_xy = canonical_float(-size.scale_y * size.height * rotation.sin_angle);
        instance.world_tx = canonical_float(position.x);
        instance.world_yx = canonical_float(size.scale_x * size.width * rotation.sin_angle);
        instance.world_yy = canonical_float(size.scale_y * size.height * rotation.cos_angle);
        instance.world_ty = canonical_float(position.y);
        instance.u0 = canonical_float(uv.u0);
        instance.v0 = canonical_float(uv.v0);
        instance.u1 = canonical_float(uv.u1);
        instance.v1 = canonical_float(uv.v1);
        instance.color_r = canonical_float(color.r);
        instance.color_g = canonical_float(color.g);
        instance.color_b = canonical_float(color.b);
        instance.color_a = canonical_float(color.a);
        instance.normal_scale = 1.0f;
        instance.pad0 = 0.0f;
        instance.pad1 = 0.0f;
        instance.pad2 = 0.0f;
        instance.pad3 = 0.0f;
        instance.pad4 = 0.0f;
    }

    void run_scatter(ScatterJob* job)
    {
        for (std::uint32_t index = job->begin; index < job->end; ++index)
        {
            write_axis_at(*job->scene,
                          index,
                          job->dest[job->cursor[job->scene->batch_keys[index].material_index]++]);
        }
    }

    struct ScatterCtx
    {
        ScatterJob* jobs;
    };

    void run_scatter_at(void* opaque, std::uint32_t worker)
    {
        run_scatter(&(static_cast<ScatterCtx*>(opaque)->jobs[worker]));
    }

    void write_axis_instances(const RenderScene& scene,
                              const AxisBins& bins,
                              GpuSpriteInstance* dest,
                              std::uint32_t ranges,
                              std::uint32_t* span_counts)
    {
        if (ranges <= 1u || span_counts == nullptr)
        {
            std::uint32_t cursor[256];
            std::uint32_t sum = 0;

            for (std::uint32_t bin = 0; bin <= bins.max_material; ++bin)
            {
                cursor[bin] = sum;
                sum += bins.count[bin];
            }

            for (std::uint32_t index = 0; index < scene.sprite_count; ++index)
            {
                write_axis_at(scene, index, dest[cursor[scene.batch_keys[index].material_index]++]);
            }

            return;
        }

        std::uint32_t* cursors = span_counts + static_cast<std::size_t>(ranges) * 256u;
        std::uint32_t packed = 0;

        for (std::uint32_t bin = 0; bin <= bins.max_material; ++bin)
        {
            std::uint32_t within = 0;

            for (std::uint32_t worker = 0; worker < ranges; ++worker)
            {
                cursors[static_cast<std::size_t>(worker) * 256u + bin] = packed + within;
                within += span_counts[static_cast<std::size_t>(worker) * 256u + bin];
            }

            packed += bins.count[bin];
        }

        ScatterJob jobs[64];

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            jobs[worker].scene = &scene;
            jobs[worker].dest = dest;
            jobs[worker].cursor = cursors + static_cast<std::size_t>(worker) * 256u;
            jobs[worker].begin = span_begin(worker, scene.sprite_count, ranges);
            jobs[worker].end = span_begin(worker + 1u, scene.sprite_count, ranges);
        }

        ScatterCtx scatter{jobs};
        worker_pool().run(ranges, run_scatter_at, &scatter);
    }

    void write_axis_draws(const RenderScene& scene,
                          const SpriteOrder* order,
                          const AxisBins& bins,
                          CommandStream& out)
    {
        std::uint32_t draw_index = 0;
        std::uint32_t instance_cursor = 0;

        for (std::uint32_t bin = 0; bin <= bins.max_material; ++bin)
        {
            if (bins.count[bin] == 0u)
            {
                continue;
            }

            const std::uint32_t source = bins.first[bin];
            write_draw(order[source],
                       load_hot(scene, source),
                       draw_index,
                       instance_cursor,
                       bins.count[bin],
                       out.draws[draw_index]);
            instance_cursor += bins.count[bin];
            ++draw_index;
        }
    }

    void write_stream(const RenderScene& scene,
                      const CameraMatrices& matrices,
                      const SpriteOrder* order,
                      const GpuSpriteInstance* scratch,
                      std::uint32_t batch_count,
                      std::uint32_t ranges_used,
                      const LightGrid& grid,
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
                       load_hot(scene, order[run_begin].index),
                       draw_index,
                       instance_cursor,
                       run_count,
                       out.draws[draw_index]);
            instance_cursor += run_count;
            ++draw_index;
        }

        write_frame(scene, matrices, batch_count, ranges_used, grid, out);
    }

    struct EvalSpan
    {
        AxisBins bins;
        std::uint64_t first_lo;
        std::uint64_t last_lo;
        EStatus status;
        std::uint32_t fail_at;
        std::uint32_t begin;
        std::uint32_t end;
        bool saw;
    };

    struct EvalCtx
    {
        const RenderScene* scene;
        SpriteOrder* orders;
        EvalSpan* spans;
    };

    struct EvalTls
    {
        EvalSpan spans[64];
    };

    EvalTls& eval_tls()
    {
        static thread_local EvalTls tls;
        return tls;
    }

    void run_eval(void* opaque, std::uint32_t worker)
    {
        EvalCtx* ctx = static_cast<EvalCtx*>(opaque);
        EvalSpan& span = ctx->spans[worker];
        span.bins = {};
        span.bins.eligible = true;
        span.status = EStatus::Ok;
        span.fail_at = 0;
        span.saw = false;

        for (std::uint32_t index = span.begin; index < span.end; ++index)
        {
            SpriteKey key{};
            const HotSprite sprite = load_hot(*ctx->scene, index);
            const EStatus status = evaluate_sprite(*ctx->scene, sprite, key);

            if (status != EStatus::Ok)
            {
                span.status = status;
                span.fail_at = index;
                return;
            }

            ctx->orders[index].index = index;
            ctx->orders[index].key = key;

            if (!span.saw)
            {
                span.first_lo = key.lo;
                span.saw = true;
            }

            span.last_lo = key.lo;
            note_axis(span.bins, index, sprite, key);
        }
    }

    EStatus eval_parallel(const RenderScene& scene,
                          SpriteOrder* orders,
                          std::uint32_t ranges,
                          std::uint32_t* span_counts,
                          AxisBins& bins)
    {
        EvalSpan* spans = eval_tls().spans;
        EvalCtx ctx{&scene, orders, spans};

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            spans[worker].begin = span_begin(worker, scene.sprite_count, ranges);
            spans[worker].end = span_begin(worker + 1u, scene.sprite_count, ranges);
        }

        worker_pool().run(ranges, run_eval, &ctx);

        EStatus failure = EStatus::Ok;
        std::uint32_t failure_at = 0;
        bool failed = false;

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            if (spans[worker].status == EStatus::Ok)
            {
                continue;
            }

            if (!failed || spans[worker].fail_at < failure_at)
            {
                failed = true;
                failure = spans[worker].status;
                failure_at = spans[worker].fail_at;
            }
        }

        if (failed)
        {
            return failure;
        }

        bins = {};
        bins.eligible = true;

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            const EvalSpan& span = spans[worker];

            if (!span.bins.eligible)
            {
                bins.eligible = false;
            }

            if (span.bins.bad_product)
            {
                bins.bad_product = true;
            }

            if (worker > 0u && span.saw && spans[worker - 1u].saw &&
                (span.bins.group != spans[0].bins.group ||
                 spans[worker - 1u].last_lo > span.first_lo))
            {
                bins.eligible = false;
            }

            for (std::uint32_t bin = 0; bin < 256u; ++bin)
            {
                const std::uint32_t count = span.bins.count[bin];
                span_counts[static_cast<std::size_t>(worker) * 256u + bin] = count;

                if (count == 0u)
                {
                    continue;
                }

                if (bins.count[bin] == 0u)
                {
                    bins.first[bin] = span.bins.first[bin];
                    ++bins.batches;
                }

                bins.count[bin] += count;

                if (bin > bins.max_material)
                {
                    bins.max_material = bin;
                }
            }
        }

        return EStatus::Ok;
    }

    constexpr std::uint32_t k_group_cap = 64;
    constexpr std::uint32_t k_pass_span = 2;
    constexpr std::uint32_t k_layer_span = 256;
    constexpr std::uint32_t k_pipeline_span = 4;
    constexpr std::uint32_t k_group_bits = k_pass_span * k_layer_span * k_pipeline_span;
    constexpr std::uint32_t k_group_words = k_group_bits / 64u;

    struct GroupBits
    {
        std::uint64_t word[k_group_words];
        std::uint32_t max_material;
        std::uint64_t first_lo;
        std::uint64_t last_lo;
        bool wide;
        bool any_rotation;
        bool bad_product;
        bool lo_sorted;
        bool saw;
    };

    enum class EPlace : std::uint8_t
    {
        Skip = 0,
        Done,
        Failed,
    };

    void note_group(GroupBits& bits, const HotSprite& sprite, const SpriteKey& key)
    {
        if (sprite.rotation != 0.0f)
        {
            bits.any_rotation = true;
        }
        else if (!finite_float(sprite.scale_x * sprite.width) ||
                 !finite_float(sprite.scale_y * sprite.height))
        {
            bits.bad_product = true;
        }

        const std::uint32_t material = static_cast<std::uint32_t>(key.hi);

        if (material >= 256u)
        {
            bits.wide = true;
        }
        else if (material > bits.max_material)
        {
            bits.max_material = material;
        }

        const std::uint32_t top = static_cast<std::uint32_t>(key.hi >> 32);
        const std::uint32_t pipeline = top & 0xffffu;
        const std::uint32_t layer = (top >> 16) & 0xffu;
        const std::uint32_t pass = top >> 24;

        if (pass >= k_pass_span || pipeline >= k_pipeline_span)
        {
            bits.wide = true;
        }
        else
        {
            // Pass, then layer, then pipeline. That is the order of SpriteKey::hi.
            const std::uint32_t bit = ((pass * k_layer_span) + layer) * k_pipeline_span + pipeline;
            bits.word[bit >> 6] |= std::uint64_t{1} << (bit & 63u);
        }

        if (!bits.saw)
        {
            bits.first_lo = key.lo;
            bits.saw = true;
        }
        else if (key.lo < bits.last_lo)
        {
            bits.lo_sorted = false;
        }

        bits.last_lo = key.lo;
    }

    struct GroupScanJob
    {
        const RenderScene* scene;
        const SpriteOrder* order;
        GroupBits bits;
        std::uint32_t begin;
        std::uint32_t end;
    };

    struct GroupScanCtx
    {
        GroupScanJob* jobs;
    };

    void run_group_scan(void* opaque, std::uint32_t worker)
    {
        GroupScanJob& job = static_cast<GroupScanCtx*>(opaque)->jobs[worker];
        job.bits = {};
        job.bits.lo_sorted = true;

        for (std::uint32_t index = job.begin; index < job.end; ++index)
        {
            const rf::core::SpriteSize& size = job.scene->sizes[index];
            HotSprite sprite{};
            sprite.rotation = job.scene->rotations[index].angle;
            sprite.scale_x = size.scale_x;
            sprite.scale_y = size.scale_y;
            sprite.width = size.width;
            sprite.height = size.height;
            note_group(job.bits, sprite, job.order[index].key);
        }
    }

    bool merge_groups(const GroupScanJob* jobs, std::uint32_t ranges, GroupBits& out)
    {
        out = {};
        out.lo_sorted = true;
        bool previous = false;
        std::uint64_t previous_lo = 0;

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            const GroupBits& bits = jobs[worker].bits;

            if (bits.wide)
            {
                return false;
            }

            if (bits.any_rotation)
            {
                out.any_rotation = true;
            }

            if (bits.bad_product)
            {
                out.bad_product = true;
            }

            if (!bits.saw)
            {
                continue;
            }

            if (bits.max_material > out.max_material)
            {
                out.max_material = bits.max_material;
            }

            for (std::uint32_t word = 0; word < k_group_words; ++word)
            {
                out.word[word] |= bits.word[word];
            }

            if (!bits.lo_sorted || (previous && bits.first_lo < previous_lo))
            {
                out.lo_sorted = false;
            }

            previous = true;
            previous_lo = bits.last_lo;
        }

        return out.lo_sorted;
    }

    std::uint32_t count_group_bits(const GroupBits& bits)
    {
        std::uint32_t count = 0;

        for (std::uint32_t word = 0; word < k_group_words; ++word)
        {
            count += static_cast<std::uint32_t>(std::popcount(bits.word[word]));
        }

        return count;
    }

    void fill_group_ranks(const GroupBits& bits, std::uint16_t* rank_of)
    {
        std::uint32_t rank = 0;

        for (std::uint32_t bit = 0; bit < k_group_bits; ++bit)
        {
            const std::uint64_t mask = std::uint64_t{1} << (bit & 63u);

            if ((bits.word[bit >> 6] & mask) == 0u)
            {
                continue;
            }

            rank_of[bit] = static_cast<std::uint16_t>(rank);
            ++rank;
        }
    }

    std::uint32_t group_bin(const SpriteKey& key,
                            const std::uint16_t* rank_of,
                            std::uint32_t stride)
    {
        const std::uint32_t top = static_cast<std::uint32_t>(key.hi >> 32);
        const std::uint32_t pipeline = top & 0xffffu;
        const std::uint32_t layer = (top >> 16) & 0xffu;
        const std::uint32_t pass = top >> 24;
        const std::uint32_t bit = ((pass * k_layer_span) + layer) * k_pipeline_span + pipeline;
        const std::uint32_t material = static_cast<std::uint32_t>(key.hi);
        return static_cast<std::uint32_t>(rank_of[bit]) * stride + material;
    }

    struct GroupCountJob
    {
        const SpriteOrder* order;
        const std::uint16_t* rank_of;
        std::uint32_t* counts;
        std::uint32_t* firsts;
        std::uint32_t stride;
        std::uint32_t begin;
        std::uint32_t end;
    };

    struct GroupCountCtx
    {
        GroupCountJob* jobs;
    };

    void run_group_count(void* opaque, std::uint32_t worker)
    {
        GroupCountJob& job = static_cast<GroupCountCtx*>(opaque)->jobs[worker];

        for (std::uint32_t index = job.begin; index < job.end; ++index)
        {
            const std::uint32_t bin = group_bin(job.order[index].key, job.rank_of, job.stride);

            if (job.counts[bin] == 0u)
            {
                job.firsts[bin] = index;
            }

            ++job.counts[bin];
        }
    }

    struct ProductJob
    {
        const RenderScene* scene;
        std::uint32_t begin;
        std::uint32_t end;
        bool finite;
    };

    struct ProductCtx
    {
        ProductJob* jobs;
    };

    void run_products(void* opaque, std::uint32_t worker)
    {
        ProductJob& job = static_cast<ProductCtx*>(opaque)->jobs[worker];
        job.finite = true;

        for (std::uint32_t index = job.begin; index < job.end; ++index)
        {
            const rf::core::SpriteRotation& rotation = job.scene->rotations[index];
            const rf::core::SpriteSize& size = job.scene->sizes[index];
            const float xx = size.scale_x * size.width * rotation.cos_angle;
            const float xy = -size.scale_y * size.height * rotation.sin_angle;
            const float yx = size.scale_x * size.width * rotation.sin_angle;
            const float yy = size.scale_y * size.height * rotation.cos_angle;

            if (!finite_float(xx) || !finite_float(xy) || !finite_float(yx) || !finite_float(yy))
            {
                job.finite = false;
                return;
            }
        }
    }

    struct GroupWriteJob
    {
        const RenderScene* scene;
        const SpriteOrder* order;
        const std::uint16_t* rank_of;
        GpuSpriteInstance* dest;
        std::uint32_t* cursors;
        std::uint32_t stride;
        std::uint32_t begin;
        std::uint32_t end;
    };

    struct GroupWriteCtx
    {
        GroupWriteJob* jobs;
    };

    void run_group_write(void* opaque, std::uint32_t worker)
    {
        GroupWriteJob& job = static_cast<GroupWriteCtx*>(opaque)->jobs[worker];

        for (std::uint32_t index = job.begin; index < job.end; ++index)
        {
            const std::uint32_t bin = group_bin(job.order[index].key, job.rank_of, job.stride);
            GpuSpriteInstance& slot = job.dest[job.cursors[bin]++];
            write_axis_at(*job.scene, index, slot);
        }
    }

    EPlace place_groups(const RenderScene& scene,
                        const CameraMatrices& matrices,
                        SpriteOrder* order,
                        std::uint32_t ranges,
                        CommandStream& out,
                        EStatus& status)
    {
        if (ranges == 0u || ranges > k_group_cap)
        {
            return EPlace::Skip;
        }

        GroupScanJob scans[k_group_cap];

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            scans[worker].scene = &scene;
            scans[worker].order = order;
            scans[worker].begin = span_begin(worker, scene.sprite_count, ranges);
            scans[worker].end = span_begin(worker + 1u, scene.sprite_count, ranges);
        }

        GroupScanCtx scan_ctx{scans};
        worker_pool().run(ranges, run_group_scan, &scan_ctx);
        GroupBits bits{};

        if (!merge_groups(scans, ranges, bits))
        {
            return EPlace::Skip;
        }

        const std::uint32_t groups = count_group_bits(bits);

        if (groups == 0u || groups > k_group_cap)
        {
            return EPlace::Skip;
        }

        const std::uint32_t stride = bits.max_material + 1u;
        const std::uint32_t nbins = groups * stride;
        const std::size_t row = static_cast<std::size_t>(nbins);
        const std::size_t rows = static_cast<std::size_t>(ranges);

        if (row > std::numeric_limits<std::size_t>::max() / rows / 3u)
        {
            status = EStatus::OutOfMemory;
            return EPlace::Failed;
        }

        const std::size_t entries = rows * row * 3u + row;
        std::uint32_t* block = static_cast<std::uint32_t*>(
            thread_blocks().group_hist.ensure(entries * sizeof(std::uint32_t)));

        if (block == nullptr)
        {
            status = EStatus::OutOfMemory;
            return EPlace::Failed;
        }

        std::uint32_t* counts = block;
        std::uint32_t* firsts = counts + rows * row;
        std::uint32_t* cursors = firsts + rows * row;
        std::uint32_t* totals = cursors + rows * row;
        std::memset(counts, 0, rows * row * sizeof(std::uint32_t));
        std::uint16_t rank_of[k_group_bits];
        fill_group_ranks(bits, rank_of);
        GroupCountJob count_jobs[k_group_cap];

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            count_jobs[worker].order = order;
            count_jobs[worker].rank_of = rank_of;
            count_jobs[worker].counts = counts + static_cast<std::size_t>(worker) * row;
            count_jobs[worker].firsts = firsts + static_cast<std::size_t>(worker) * row;
            count_jobs[worker].stride = stride;
            count_jobs[worker].begin = scans[worker].begin;
            count_jobs[worker].end = scans[worker].end;
        }

        GroupCountCtx count_ctx{count_jobs};
        worker_pool().run(ranges, run_group_count, &count_ctx);
        std::uint32_t packed = 0;
        std::uint32_t batches = 0;

        for (std::uint32_t bin = 0; bin < nbins; ++bin)
        {
            std::uint32_t within = 0;
            bool saw = false;

            for (std::uint32_t worker = 0; worker < ranges; ++worker)
            {
                const std::size_t slot = static_cast<std::size_t>(worker) * row + bin;
                const std::uint32_t count = counts[slot];
                cursors[slot] = packed + within;

                if (count != 0u && !saw)
                {
                    totals[bin] = firsts[slot];
                    saw = true;
                }

                within += count;
            }

            if (within != 0u)
            {
                ++batches;
            }

            firsts[bin] = saw ? totals[bin] : 0u;
            totals[bin] = within;
            packed += within;
        }

        if (batches > 65536u || batches > out.draw_capacity)
        {
            status = EStatus::OutOfCapacity;
            return EPlace::Failed;
        }

        if (batches > 0u && out.draws == nullptr)
        {
            status = EStatus::InvalidArgument;
            return EPlace::Failed;
        }

        if (bits.bad_product)
        {
            status = EStatus::InvalidArgument;
            return EPlace::Failed;
        }

        if (bits.any_rotation)
        {
            ProductJob product_jobs[k_group_cap];

            for (std::uint32_t worker = 0; worker < ranges; ++worker)
            {
                product_jobs[worker].scene = &scene;
                product_jobs[worker].begin = scans[worker].begin;
                product_jobs[worker].end = scans[worker].end;
                product_jobs[worker].finite = true;
            }

            ProductCtx product_ctx{product_jobs};
            worker_pool().run(ranges, run_products, &product_ctx);

            for (std::uint32_t worker = 0; worker < ranges; ++worker)
            {
                if (!product_jobs[worker].finite)
                {
                    status = EStatus::InvalidArgument;
                    return EPlace::Failed;
                }
            }
        }

        LightGrid grid{};
        status = prepare_light_grid(scene, out, grid);

        if (status != EStatus::Ok)
        {
            return EPlace::Failed;
        }

        GroupWriteJob write_jobs[k_group_cap];

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            write_jobs[worker].scene = &scene;
            write_jobs[worker].order = order;
            write_jobs[worker].rank_of = rank_of;
            write_jobs[worker].dest = out.instances;
            write_jobs[worker].cursors = cursors + static_cast<std::size_t>(worker) * row;
            write_jobs[worker].stride = stride;
            write_jobs[worker].begin = scans[worker].begin;
            write_jobs[worker].end = scans[worker].end;
        }

        GroupWriteCtx write_ctx{write_jobs};
        worker_pool().run(ranges, run_group_write, &write_ctx);

        std::uint32_t draw_index = 0;
        std::uint32_t instance_cursor = 0;

        for (std::uint32_t bit = 0; bit < k_group_bits; ++bit)
        {
            const std::uint64_t mask = std::uint64_t{1} << (bit & 63u);

            if ((bits.word[bit >> 6] & mask) == 0u)
            {
                continue;
            }

            const std::uint32_t rank = rank_of[bit];

            for (std::uint32_t material = 0; material < stride; ++material)
            {
                const std::uint32_t bin = rank * stride + material;

                if (totals[bin] == 0u)
                {
                    continue;
                }

                const std::uint32_t source = firsts[bin];
                write_draw(order[source],
                           load_hot(scene, source),
                           draw_index,
                           instance_cursor,
                           totals[bin],
                           out.draws[draw_index]);
                instance_cursor += totals[bin];
                ++draw_index;
            }
        }

        write_frame(scene, matrices, batches, ranges, grid, out);
        return EPlace::Done;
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

        const EStatus columns = require_columns(scene);

        if (columns != EStatus::Ok)
        {
            return columns;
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
        AxisBins bins{};
        bins.eligible = true;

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

        const std::uint32_t ranges_used = ranges_for(desc.thread_count, scene.sprite_count);
        constexpr std::uint32_t k_span_cap = 64;
        std::uint32_t* span_counts = nullptr;

        if (ranges_used > 1u && ranges_used <= k_span_cap && scene.sprite_count > 1u)
        {
            const std::size_t words = static_cast<std::size_t>(ranges_used) * 256u;
            span_counts = static_cast<std::uint32_t*>(
                thread_blocks().span_counts.ensure(words * 2u * sizeof(std::uint32_t)));

            if (span_counts != nullptr)
            {
                std::memset(span_counts, 0, words * sizeof(std::uint32_t));
            }
        }

        if (span_counts != nullptr && store.data != nullptr)
        {
            const EStatus status = eval_parallel(scene, store.data, ranges_used, span_counts, bins);

            if (status != EStatus::Ok)
            {
                return status;
            }
        }
        else
        {
            for (std::uint32_t i = 0; i < scene.sprite_count; ++i)
            {
                SpriteKey key{};
                const HotSprite sprite = load_hot(scene, i);
                const EStatus status = evaluate_sprite(scene, sprite, key);

                if (status != EStatus::Ok)
                {
                    return status;
                }

                if (store.data != nullptr)
                {
                    store.data[i].index = i;
                    store.data[i].key = key;
                }

                note_axis(bins, i, sprite, key);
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

        if (scene.sprite_count > 0)
        {
            const EStatus allocated = allocate_instances(instances, scene.sprite_count);

            if (allocated != EStatus::Ok)
            {
                return allocated;
            }
        }

        if (bins.eligible && scene.sprite_count > 1u && store.data != nullptr)
        {
            if (bins.batches > 65536u)
            {
                return EStatus::OutOfCapacity;
            }

            if (bins.batches > out.draw_capacity)
            {
                return EStatus::OutOfCapacity;
            }

            if (bins.batches > 0u && out.draws == nullptr)
            {
                return EStatus::InvalidArgument;
            }

            if (bins.bad_product)
            {
                return EStatus::InvalidArgument;
            }

            LightGrid grid{};
            const EStatus lights = prepare_light_grid(scene, out, grid);

            if (lights != EStatus::Ok)
            {
                return lights;
            }

            write_axis_instances(scene, bins, out.instances, ranges_used, span_counts);
            write_axis_draws(scene, store.data, bins, out);
            write_frame(scene, matrices, bins.batches, ranges_used, grid, out);
            return EStatus::Ok;
        }

        if (scene.sprite_count > 1u && store.data != nullptr)
        {
            EStatus placed = EStatus::Ok;
            const EPlace place =
                place_groups(scene, matrices, store.data, ranges_used, out, placed);

            if (place == EPlace::Failed)
            {
                return placed;
            }

            if (place == EPlace::Done)
            {
                return EStatus::Ok;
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

        LightGrid grid{};
        const EStatus lights = prepare_light_grid(scene, out, grid);

        if (lights != EStatus::Ok)
        {
            return lights;
        }

        write_stream(scene,
                     matrices,
                     store.data,
                     instances.data,
                     batch_count,
                     ranges_used,
                     grid,
                     out);
        return EStatus::Ok;
    }
} // namespace rf::core
