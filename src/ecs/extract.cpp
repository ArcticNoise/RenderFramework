#include <ecs/Entity.hpp>
#include <ecs/World.hpp>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_batch_key.hpp>
#include <rf/core/sprite_color.hpp>
#include <rf/core/sprite_position.hpp>
#include <rf/core/sprite_rotation.hpp>
#include <rf/core/sprite_size.hpp>
#include <rf/core/sprite_uv.hpp>
#include <rf/ecs/extract.hpp>
#include <rf/ecs/sprite_renderer.hpp>
#include <thread>
#include <vector>

namespace
{
    using rf::core::RenderScene;
    using rf::core::SpriteBatchKey;
    using rf::ecs::SpriteRenderer;

    void write_columns(RenderScene& scene,
                       std::uint32_t index,
                       const SpriteRenderer& sprite,
                       std::uint32_t entity_index,
                       std::uint32_t entity_generation)
    {
        scene.positions[index] = rf::core::SpritePosition{sprite.x, sprite.y};
        scene.sizes[index] =
            rf::core::SpriteSize{sprite.scale_x, sprite.scale_y, sprite.width, sprite.height};
        scene.rotations[index].angle = sprite.rotation;
        scene.uvs[index] = rf::core::SpriteUv{sprite.uv_rect[0],
                                              sprite.uv_rect[1],
                                              sprite.uv_rect[2],
                                              sprite.uv_rect[3]};
        scene.colors[index] = rf::core::SpriteColor{sprite.color[0],
                                                    sprite.color[1],
                                                    sprite.color[2],
                                                    sprite.color[3]};
        scene.batch_keys[index] = SpriteBatchKey{sprite.layer,
                                                 sprite.material.index,
                                                 sprite.material.generation,
                                                 entity_index,
                                                 entity_generation};
    }

    bool identity_less(const SpriteBatchKey& left, const SpriteBatchKey& right)
    {
        if (left.entity_index != right.entity_index)
        {
            return left.entity_index < right.entity_index;
        }

        return left.entity_generation < right.entity_generation;
    }

    bool identity_ordered(const SpriteBatchKey* keys, std::uint32_t count)
    {
        for (std::uint32_t index = 1; index < count; ++index)
        {
            if (identity_less(keys[index], keys[index - 1]))
            {
                return false;
            }
        }

        return true;
    }

    template <typename T>
    void permute_column(T* column, const std::uint32_t* source, std::uint32_t count)
    {
        std::vector<T> ordered(count);

        for (std::uint32_t index = 0; index < count; ++index)
        {
            ordered[index] = column[source[index]];
        }

        for (std::uint32_t index = 0; index < count; ++index)
        {
            column[index] = ordered[index];
        }
    }

    void order_columns(RenderScene& scene, std::uint32_t count)
    {
        if (count < 2u || identity_ordered(scene.batch_keys, count))
        {
            return;
        }

        std::vector<std::uint32_t> source(count);

        for (std::uint32_t index = 0; index < count; ++index)
        {
            source[index] = index;
        }

        std::stable_sort(source.begin(),
                         source.end(),
                         [&](std::uint32_t left, std::uint32_t right)
                         {
                             return identity_less(scene.batch_keys[left], scene.batch_keys[right]);
                         });
        permute_column(scene.positions, source.data(), count);
        permute_column(scene.sizes, source.data(), count);
        permute_column(scene.rotations, source.data(), count);
        permute_column(scene.uvs, source.data(), count);
        permute_column(scene.colors, source.data(), count);
        permute_column(scene.batch_keys, source.data(), count);
    }

    rf::core::EStatus columns_present(const RenderScene& scene)
    {
        if (scene.positions == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (scene.sizes == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (scene.rotations == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (scene.uvs == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (scene.colors == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (scene.batch_keys == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        return rf::core::EStatus::Ok;
    }

    struct RotSpan
    {
        rf::core::SpriteRotation* rotations = nullptr;
        std::uint32_t begin = 0;
        std::uint32_t end = 0;
    };

    struct RotCtx
    {
        RotSpan* spans = nullptr;
    };

    void run_rotations(void* opaque, std::uint32_t worker)
    {
        const RotSpan span = static_cast<RotCtx*>(opaque)->spans[worker];

        for (std::uint32_t index = span.begin; index < span.end; ++index)
        {
            rf::core::store_sprite_rotation(span.rotations[index].angle, span.rotations[index]);
        }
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

    void finish_rotations(RenderScene& scene, std::uint32_t count)
    {
        if (count == 0u)
        {
            return;
        }

        unsigned reported = std::thread::hardware_concurrency();

        if (reported == 0u)
        {
            reported = 1u;
        }

        std::uint32_t ranges = static_cast<std::uint32_t>(reported);

        if (ranges > count)
        {
            ranges = count;
        }

        if (ranges <= 1u)
        {
            for (std::uint32_t index = 0; index < count; ++index)
            {
                rf::core::store_sprite_rotation(scene.rotations[index].angle,
                                                scene.rotations[index]);
            }

            return;
        }

        std::vector<RotSpan> spans(ranges);

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            spans[worker].rotations = scene.rotations;
            spans[worker].begin = span_begin(worker, count, ranges);
            spans[worker].end = span_begin(worker + 1u, count, ranges);
        }

        RotCtx ctx{spans.data()};
        worker_pool().run(ranges, run_rotations, &ctx);
    }
} // namespace

namespace rf::ecs
{
    rf::core::EStatus extract(::ecs::World& world, rf::core::RenderScene& scene)
    {
        const std::size_t found = world.query<const SpriteRenderer>().count();

        if (found > scene.sprite_capacity)
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (found > 0)
        {
            const rf::core::EStatus columns = columns_present(scene);

            if (columns != rf::core::EStatus::Ok)
            {
                return columns;
            }
        }

        std::uint32_t written = 0;
        world.query<const SpriteRenderer>().each(
            [&](::ecs::Entity entity, const SpriteRenderer& sprite)
            {
                write_columns(scene, written, sprite, entity.index, entity.generation);
                ++written;
            });
        order_columns(scene, written);
        finish_rotations(scene, written);
        scene.sprite_count = written;
        return rf::core::EStatus::Ok;
    }
} // namespace rf::ecs
