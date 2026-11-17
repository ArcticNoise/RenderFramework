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
        rf::core::store_sprite_rotation(sprite.rotation, scene.rotations[index]);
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

    void order_columns(RenderScene& scene, std::uint32_t count, bool ordered)
    {
        if (count < 2u || ordered)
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

    struct SpriteRun
    {
        const SpriteRenderer* sprites = nullptr;
        std::uint32_t out_begin = 0;
        std::uint32_t count = 0;
    };

    struct FillSpan
    {
        std::uint32_t run_begin = 0;
        std::uint32_t run_end = 0;
        std::uint32_t out_begin = 0;
        std::uint32_t out_end = 0;
        std::uint8_t ordered = 0;
    };

    struct FillScratch
    {
        std::vector<SpriteRun> runs;
        std::vector<::ecs::Entity> ties;
        std::vector<FillSpan> spans;
    };

    struct FillCtx
    {
        const SpriteRun* runs = nullptr;
        const ::ecs::Entity* ties = nullptr;
        RenderScene* scene = nullptr;
        FillSpan* spans = nullptr;
    };

    std::uint32_t g_extract_worker_limit = 0;

    FillScratch& fill_scratch()
    {
        static thread_local FillScratch scratch;
        return scratch;
    }

    bool fill_runs(const SpriteRun* runs,
                   std::uint32_t begin,
                   std::uint32_t end,
                   const ::ecs::Entity* ties,
                   RenderScene& scene)
    {
        std::uint32_t out_begin = 0;
        std::uint32_t out_end = 0;
        bool any = false;

        for (std::uint32_t run_index = begin; run_index < end; ++run_index)
        {
            const SpriteRun& run = runs[run_index];

            if (!any)
            {
                out_begin = run.out_begin;
                any = true;
            }

            out_end = run.out_begin + run.count;

            for (std::uint32_t local = 0; local < run.count; ++local)
            {
                const std::uint32_t index = run.out_begin + local;
                const ::ecs::Entity entity = ties[index];
                write_columns(scene, index, run.sprites[local], entity.index, entity.generation);
            }
        }

        if (!any || out_end - out_begin < 2u)
        {
            return true;
        }

        return identity_ordered(scene.batch_keys + out_begin, out_end - out_begin);
    }

    void run_fill(void* opaque, std::uint32_t worker)
    {
        FillCtx* ctx = static_cast<FillCtx*>(opaque);
        FillSpan& span = ctx->spans[worker];
        span.ordered =
            fill_runs(ctx->runs, span.run_begin, span.run_end, ctx->ties, *ctx->scene) ? 1u : 0u;
    }

    bool spans_ordered(const RenderScene& scene, const FillSpan* spans, std::uint32_t ranges)
    {
        for (std::uint32_t worker = 0u; worker < ranges; ++worker)
        {
            if (spans[worker].ordered == 0u)
            {
                return false;
            }
        }

        for (std::uint32_t worker = 1u; worker < ranges; ++worker)
        {
            const std::uint32_t previous = spans[worker - 1u].out_end - 1u;
            const std::uint32_t next = spans[worker].out_begin;

            if (identity_less(scene.batch_keys[next], scene.batch_keys[previous]))
            {
                return false;
            }
        }

        return true;
    }

    std::uint32_t worker_ranges(std::uint32_t run_count)
    {
        if (run_count <= 1u)
        {
            return run_count;
        }

        std::uint32_t reported = g_extract_worker_limit;

        if (reported == 0u)
        {
            const unsigned hardware = std::thread::hardware_concurrency();
            reported = hardware == 0u ? 1u : static_cast<std::uint32_t>(hardware);
        }

        if (reported > run_count)
        {
            reported = run_count;
        }

        if (reported == 0u)
        {
            reported = 1u;
        }

        return reported;
    }

    std::uint32_t record_runs(::ecs::World& world, FillScratch& scratch, std::uint32_t count)
    {
        scratch.runs.clear();

        if (count == 0u)
        {
            return 0u;
        }

        if (scratch.ties.size() < count)
        {
            scratch.ties.resize(count);
        }

        ::ecs::Entity* const ties = scratch.ties.data();
        const SpriteRenderer* base = nullptr;
        std::uint32_t length = 0;
        std::uint32_t out = 0;
        std::uint32_t run_out = 0;
        world.query<const SpriteRenderer>().each(
            [&](const ::ecs::Entity& entity, const SpriteRenderer& sprite)
            {
                const SpriteRenderer* pointer = &sprite;

                if (length == 0u || pointer != base + length)
                {
                    if (length != 0u)
                    {
                        scratch.runs.push_back(SpriteRun{base, run_out, length});
                    }

                    base = pointer;
                    length = 0u;
                    run_out = out;
                }

                ties[out] = entity;
                ++length;
                ++out;
            });

        if (length != 0u)
        {
            scratch.runs.push_back(SpriteRun{base, run_out, length});
        }

        return out;
    }

    bool fill_recorded(RenderScene& scene, FillScratch& scratch)
    {
        const std::uint32_t run_count = static_cast<std::uint32_t>(scratch.runs.size());
        const std::uint32_t ranges = worker_ranges(run_count);

        if (ranges <= 1u)
        {
            return fill_runs(scratch.runs.data(), 0u, run_count, scratch.ties.data(), scene);
        }

        scratch.spans.resize(ranges);

        for (std::uint32_t worker = 0; worker < ranges; ++worker)
        {
            FillSpan& span = scratch.spans[worker];
            span.run_begin = span_begin(worker, run_count, ranges);
            span.run_end = span_begin(worker + 1u, run_count, ranges);
            span.out_begin = scratch.runs[span.run_begin].out_begin;
            const SpriteRun& last = scratch.runs[span.run_end - 1u];
            span.out_end = last.out_begin + last.count;
            span.ordered = 0;
        }

        FillCtx ctx{scratch.runs.data(), scratch.ties.data(), &scene, scratch.spans.data()};
        worker_pool().run(ranges, run_fill, &ctx);
        return spans_ordered(scene, scratch.spans.data(), ranges);
    }
} // namespace

namespace rf::ecs
{
    void set_extract_workers_for_test(std::uint32_t workers)
    {
        g_extract_worker_limit = workers;
    }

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

        FillScratch& scratch = fill_scratch();
        const std::uint32_t written =
            record_runs(world, scratch, static_cast<std::uint32_t>(found));
        const bool ordered = fill_recorded(scene, scratch);
        order_columns(scene, written, ordered);
        scene.sprite_count = written;
        return rf::core::EStatus::Ok;
    }
} // namespace rf::ecs
