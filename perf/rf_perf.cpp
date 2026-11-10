#include "generated/gl_functions.hpp"

#include <ecs/World.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numbers>
#include <rf/ecs/extract.hpp>
#include <rf/ecs/sprite_renderer.hpp>
#include <rf/rf.hpp>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include "platform/win32_lean.hpp"
#else
#include <unistd.h>
#endif

namespace
{
    constexpr std::uint32_t k_viewport_width = 1920;
    constexpr std::uint32_t k_viewport_height = 1080;
    constexpr std::uint32_t k_material_count = 8;
    constexpr std::uint32_t k_realistic_materials = 32;
    constexpr std::uint32_t k_realistic_layers = 8;
    constexpr std::uint32_t k_realistic_opaque = 16;
    constexpr std::uint32_t k_realistic_seed = 0x6D2B79F5u;

    enum class EScene : std::uint8_t
    {
        Best = 1,
        Realistic,
        Both,
    };
    constexpr std::uint32_t k_point_axis = 8;
    constexpr std::uint32_t k_point_lights = k_point_axis * k_point_axis;
    constexpr std::uint32_t k_sprite_default = 100000;
    constexpr std::uint32_t k_warmup_default = 10;
    constexpr std::uint32_t k_samples_default = 50;
    constexpr float k_half_extent_y = 540.0f;
    constexpr std::uint32_t k_tiles_x =
        (k_viewport_width + rf::core::k_tile_size - 1u) / rf::core::k_tile_size;
    constexpr std::uint32_t k_tiles_y =
        (k_viewport_height + rf::core::k_tile_size - 1u) / rf::core::k_tile_size;
    constexpr std::uint32_t k_tile_count = k_tiles_x * k_tiles_y;
    constexpr rf::gl::GLenum k_renderer = 0x1F01;

    using Clock = std::chrono::steady_clock;

    struct Options
    {
        std::uint32_t sprites = k_sprite_default;
        std::uint32_t warmup = k_warmup_default;
        std::uint32_t samples = k_samples_default;
        std::uint32_t submit_warmup = k_warmup_default;
        std::uint32_t submit_samples = k_samples_default;
        std::uint32_t threads = 0;
        EScene scene = EScene::Both;
        bool threads_set = false;
        bool submit_warmup_set = false;
        bool submit_samples_set = false;
    };

    struct Timing
    {
        double median_ms = 0.0;
        double p95_ms = 0.0;
    };

    struct Capacities
    {
        std::uint32_t draws = 0;
        std::uint32_t instances = 0;
        std::uint32_t tiles = 0;
    };

    struct Storage
    {
        std::vector<rf::core::SpritePosition> positions;
        std::vector<rf::core::SpriteSize> sizes;
        std::vector<rf::core::SpriteRotation> rotations;
        std::vector<rf::core::SpriteUv> uvs;
        std::vector<rf::core::SpriteColor> colors;
        std::vector<rf::core::SpriteBatchKey> batch_keys;
        std::vector<rf::core::MaterialDesc> materials;
        std::vector<rf::core::Light> lights;
        std::vector<rf::core::DrawSpritesCommand> draws;
        std::vector<rf::core::GpuSpriteInstance> instances;
        std::vector<rf::core::LightTile> tiles;
        rf::core::RenderScene scene{};
        rf::core::CommandStream stream{};
    };

    const char* status_name(rf::core::EStatus status)
    {
        switch (status)
        {
        case rf::core::EStatus::Ok:
            return "Ok";
        case rf::core::EStatus::InvalidArgument:
            return "InvalidArgument";
        case rf::core::EStatus::OutOfMemory:
            return "OutOfMemory";
        case rf::core::EStatus::OutOfCapacity:
            return "OutOfCapacity";
        case rf::core::EStatus::StaleHandle:
            return "StaleHandle";
        case rf::core::EStatus::Unsupported:
            return "Unsupported";
        case rf::core::EStatus::BackendFailure:
            return "BackendFailure";
        }

        return "Unknown";
    }

    void print_usage()
    {
        std::fprintf(stderr,
                     "usage: rf_perf [--sprites N] [--warmup N] [--samples N]\n"
                     "               [--threads N] [--submit-warmup N] [--submit-samples N]\n"
                     "               [--scene best|realistic|both]\n");
    }

    bool parse_u32(const char* text, std::uint32_t& out)
    {
        if (text == nullptr || text[0] == '\0')
        {
            return false;
        }

        std::uint64_t value = 0;

        for (const char* cursor = text; *cursor != '\0'; ++cursor)
        {
            if (*cursor < '0' || *cursor > '9')
            {
                return false;
            }

            value = value * 10u + static_cast<std::uint64_t>(*cursor - '0');

            if (value > std::numeric_limits<std::uint32_t>::max())
            {
                return false;
            }
        }

        out = static_cast<std::uint32_t>(value);
        return true;
    }

    bool take_u32(int argc, char** argv, int& index, std::uint32_t& out)
    {
        if (index + 1 >= argc)
        {
            return false;
        }

        ++index;
        return parse_u32(argv[index], out);
    }

    bool parse_options(int argc, char** argv, Options& options)
    {
        for (int index = 1; index < argc; ++index)
        {
            const char* arg = argv[index];

            if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0)
            {
                print_usage();
                return false;
            }

            if (std::strcmp(arg, "--sprites") == 0)
            {
                if (!take_u32(argc, argv, index, options.sprites))
                {
                    print_usage();
                    return false;
                }

                continue;
            }

            if (std::strcmp(arg, "--warmup") == 0)
            {
                if (!take_u32(argc, argv, index, options.warmup))
                {
                    print_usage();
                    return false;
                }

                continue;
            }

            if (std::strcmp(arg, "--samples") == 0)
            {
                if (!take_u32(argc, argv, index, options.samples))
                {
                    print_usage();
                    return false;
                }

                continue;
            }

            if (std::strcmp(arg, "--threads") == 0)
            {
                if (!take_u32(argc, argv, index, options.threads))
                {
                    print_usage();
                    return false;
                }

                options.threads_set = true;
                continue;
            }

            if (std::strcmp(arg, "--scene") == 0)
            {
                if (index + 1 >= argc)
                {
                    print_usage();
                    return false;
                }

                ++index;
                const char* name = argv[index];

                if (std::strcmp(name, "best") == 0)
                {
                    options.scene = EScene::Best;
                }
                else if (std::strcmp(name, "realistic") == 0)
                {
                    options.scene = EScene::Realistic;
                }
                else if (std::strcmp(name, "both") == 0)
                {
                    options.scene = EScene::Both;
                }
                else
                {
                    print_usage();
                    return false;
                }

                continue;
            }

            if (std::strcmp(arg, "--submit-warmup") == 0)
            {
                if (!take_u32(argc, argv, index, options.submit_warmup))
                {
                    print_usage();
                    return false;
                }

                options.submit_warmup_set = true;
                continue;
            }

            if (std::strcmp(arg, "--submit-samples") == 0)
            {
                if (!take_u32(argc, argv, index, options.submit_samples))
                {
                    print_usage();
                    return false;
                }

                options.submit_samples_set = true;
                continue;
            }

            print_usage();
            return false;
        }

        if (options.samples == 0 || options.submit_samples == 0)
        {
            std::fprintf(stderr, "rf_perf: sample count must be greater than 0\n");
            return false;
        }

        if (options.threads_set && options.threads == 0)
        {
            std::fprintf(stderr, "rf_perf: --threads must be greater than 0\n");
            return false;
        }

        if (!options.submit_warmup_set)
        {
            options.submit_warmup = options.warmup;
        }

        if (!options.submit_samples_set)
        {
            options.submit_samples = options.samples;
        }

        return true;
    }

    float scene_aspect()
    {
        return static_cast<float>(k_viewport_width) / static_cast<float>(k_viewport_height);
    }

    float scene_half_x()
    {
        return k_half_extent_y * scene_aspect();
    }

    std::uint32_t grid_columns(std::uint32_t count)
    {
        if (count <= 1u)
        {
            return 1u;
        }

        std::uint32_t columns = 1u;

        while (columns < count)
        {
            const std::uint64_t span =
                static_cast<std::uint64_t>(columns) * static_cast<std::uint64_t>(columns);

            if (span > std::numeric_limits<std::uint64_t>::max() / 9ull)
            {
                break;
            }

            if (span * 9ull >= static_cast<std::uint64_t>(count) * 16ull)
            {
                break;
            }

            ++columns;
        }

        return columns;
    }

    std::uint32_t grid_rows(std::uint32_t count, std::uint32_t columns)
    {
        return (count + columns - 1u) / columns;
    }

    std::uint32_t expected_draws(std::uint32_t sprites)
    {
        if (sprites == 0u)
        {
            return 0u;
        }

        if (sprites < k_material_count)
        {
            return sprites;
        }

        return k_material_count;
    }

    std::uint32_t expected_ranges(std::uint32_t threads, std::uint32_t sprites)
    {
        if (sprites == 0u)
        {
            return 0u;
        }

        if (threads < sprites)
        {
            return threads;
        }

        return sprites;
    }

    void write_camera(rf::core::Camera& camera)
    {
        camera.center_x = 0.0f;
        camera.center_y = 0.0f;
        camera.half_extent_y = k_half_extent_y;
        camera.aspect = scene_aspect();
        camera.viewport_x = 0;
        camera.viewport_y = 0;
        camera.viewport_width = k_viewport_width;
        camera.viewport_height = k_viewport_height;
        camera.clear_r = 0.0f;
        camera.clear_g = 0.0f;
        camera.clear_b = 0.0f;
        camera.clear_a = 0.0f;
    }

    rf::ecs::SpriteRenderer sprite_at(std::uint32_t index, std::uint32_t count)
    {
        const std::uint32_t columns = grid_columns(count);
        const std::uint32_t rows = grid_rows(count, columns);
        const float half_x = scene_half_x();
        const float cell_x = (half_x * 2.0f) / static_cast<float>(columns);
        const float cell_y = (k_half_extent_y * 2.0f) / static_cast<float>(rows);
        const std::uint32_t column = index % columns;
        const std::uint32_t row = index / columns;
        rf::ecs::SpriteRenderer sprite{};
        sprite.x = -half_x + (static_cast<float>(column) + 0.5f) * cell_x;
        sprite.y = -k_half_extent_y + (static_cast<float>(row) + 0.5f) * cell_y;
        sprite.rotation = 0.0f;
        sprite.scale_x = 1.0f;
        sprite.scale_y = 1.0f;
        sprite.width = cell_x * 0.5f;
        sprite.height = cell_y * 0.5f;
        sprite.uv_rect[0] = 0.0f;
        sprite.uv_rect[1] = 0.0f;
        sprite.uv_rect[2] = 1.0f;
        sprite.uv_rect[3] = 1.0f;
        sprite.color[0] = 1.0f;
        sprite.color[1] = 1.0f;
        sprite.color[2] = 1.0f;
        sprite.color[3] = 1.0f;
        sprite.layer = 0;
        sprite.material = rf::core::MaterialHandle{index % k_material_count, 1u};
        return sprite;
    }

    struct Rng
    {
        std::uint32_t state;

        std::uint32_t next()
        {
            std::uint32_t x = state;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            state = x;
            return x;
        }
    };

    const char* scene_name(EScene scene)
    {
        if (scene == EScene::Realistic)
        {
            return "realistic";
        }

        return "best";
    }

    std::uint32_t scene_materials(EScene scene)
    {
        if (scene == EScene::Realistic)
        {
            return k_realistic_materials;
        }

        return k_material_count;
    }

    std::uint32_t scene_pipelines(EScene scene)
    {
        if (scene == EScene::Realistic)
        {
            return 2u;
        }

        return 1u;
    }

    std::uint32_t scene_layers(EScene scene)
    {
        if (scene == EScene::Realistic)
        {
            return k_realistic_layers;
        }

        return 1u;
    }

    std::uint32_t scene_draw_capacity(EScene scene, std::uint32_t sprites)
    {
        if (scene != EScene::Realistic)
        {
            return k_material_count;
        }

        const std::uint32_t pairs = k_realistic_layers * k_realistic_materials;

        if (sprites < pairs)
        {
            return sprites;
        }

        return pairs;
    }

    void shuffle_sprites(std::vector<rf::ecs::SpriteRenderer>& sprites, Rng& rng)
    {
        const std::uint32_t count = static_cast<std::uint32_t>(sprites.size());

        for (std::uint32_t index = count; index > 1u; --index)
        {
            const std::uint32_t slot = rng.next() % index;
            rf::ecs::SpriteRenderer swapped = sprites[index - 1u];
            sprites[index - 1u] = sprites[slot];
            sprites[slot] = swapped;
        }
    }

    std::uint32_t build_realistic(std::vector<rf::ecs::SpriteRenderer>& sprites,
                                  std::uint32_t count)
    {
        sprites.resize(count);
        Rng rng{k_realistic_seed};
        bool seen[k_realistic_layers][k_realistic_materials] = {};
        std::uint32_t batches = 0;
        const float radians_per_degree = std::numbers::pi_v<float> / 180.0f;

        for (std::uint32_t index = 0; index < count; ++index)
        {
            rf::ecs::SpriteRenderer sprite = sprite_at(index, count);
            const std::uint32_t material = rng.next() % k_realistic_materials;
            const std::uint32_t layer = rng.next() % k_realistic_layers;
            const std::uint32_t word = rng.next();
            sprite.material = rf::core::MaterialHandle{material, 1u};
            sprite.layer = layer;

            if ((word & 1u) == 0u)
            {
                sprite.rotation = 0.0f;
            }
            else
            {
                const std::uint32_t degrees = (word % 359u) + 1u;
                sprite.rotation = static_cast<float>(degrees) * radians_per_degree;
            }

            if (!seen[layer][material])
            {
                seen[layer][material] = true;
                ++batches;
            }

            sprites[index] = sprite;
        }

        shuffle_sprites(sprites, rng);
        return batches;
    }

    rf::core::Light directional_light()
    {
        rf::core::Light light{};
        light.type = rf::core::ELightType::Directional;
        light.direction_x = 0.0f;
        light.direction_y = -1.0f;
        light.color_r = 1.0f;
        light.color_g = 1.0f;
        light.color_b = 1.0f;
        light.intensity = 1.0f;
        light.tie = 0;
        return light;
    }

    rf::core::Light point_light(std::uint32_t index)
    {
        const std::uint32_t column = index % k_point_axis;
        const std::uint32_t row = index / k_point_axis;
        const float half_x = scene_half_x();
        const float cell_x = (half_x * 2.0f) / static_cast<float>(k_point_axis);
        const float cell_y = (k_half_extent_y * 2.0f) / static_cast<float>(k_point_axis);
        rf::core::Light light{};
        light.type = rf::core::ELightType::Point;
        light.position_x = -half_x + (static_cast<float>(column) + 0.5f) * cell_x;
        light.position_y = -k_half_extent_y + (static_cast<float>(row) + 0.5f) * cell_y;
        light.color_r = 1.0f;
        light.color_g = 1.0f;
        light.color_b = 1.0f;
        light.intensity = 1.0f + static_cast<float>(index) * 0.01f;
        light.range = 400.0f;
        light.tie = index + 1u;
        return light;
    }

    bool fill_scene_tables(Storage& storage, EScene scene)
    {
        const std::uint32_t material_count = scene_materials(scene);
        rf::core::MaterialDesc source[k_realistic_materials]{};
        rf::core::MaterialHandle handles[k_realistic_materials]{};

        for (std::uint32_t index = 0; index < material_count; ++index)
        {
            source[index].albedo = rf::core::TextureHandle{index, 1u};
            source[index].normal = rf::core::TextureHandle{material_count + index, 1u};
            source[index].blend = rf::core::EBlendMode::Opaque;
            source[index].alpha_cutoff = 0.0f;

            if (scene == EScene::Realistic && index >= k_realistic_opaque)
            {
                source[index].blend = rf::core::EBlendMode::Alpha;
            }
        }

        const rf::core::EStatus materials =
            rf::core::fill_materials(storage.scene, source, material_count, handles);

        if (materials != rf::core::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: fill_materials %s\n", status_name(materials));
            return false;
        }

        storage.lights[0] = directional_light();

        for (std::uint32_t index = 0; index < k_point_lights; ++index)
        {
            storage.lights[index + 1u] = point_light(index);
        }

        storage.scene.light_count = k_point_lights + 1u;
        return true;
    }

    bool prepare_storage(Storage& storage, std::uint32_t sprite_count, EScene scene)
    {
        const std::uint32_t material_count = scene_materials(scene);
        const std::uint32_t draw_capacity = scene_draw_capacity(scene, sprite_count);
        storage.positions.resize(sprite_count);
        storage.sizes.resize(sprite_count);
        storage.rotations.resize(sprite_count);
        storage.uvs.resize(sprite_count);
        storage.colors.resize(sprite_count);
        storage.batch_keys.resize(sprite_count);
        storage.materials.resize(material_count);
        storage.lights.resize(static_cast<std::size_t>(k_point_lights) + 1u);
        storage.draws.resize(draw_capacity);
        storage.instances.resize(sprite_count);
        storage.tiles.resize(k_tile_count);

        storage.scene = {};
        write_camera(storage.scene.camera);
        storage.scene.positions = storage.positions.empty() ? nullptr : storage.positions.data();
        storage.scene.sizes = storage.sizes.empty() ? nullptr : storage.sizes.data();
        storage.scene.rotations = storage.rotations.empty() ? nullptr : storage.rotations.data();
        storage.scene.uvs = storage.uvs.empty() ? nullptr : storage.uvs.data();
        storage.scene.colors = storage.colors.empty() ? nullptr : storage.colors.data();
        storage.scene.batch_keys = storage.batch_keys.empty() ? nullptr : storage.batch_keys.data();
        storage.scene.sprite_count = 0;
        storage.scene.sprite_capacity = sprite_count;
        storage.scene.materials = storage.materials.data();
        storage.scene.material_count = 0;
        storage.scene.material_capacity = material_count;
        storage.scene.lights = storage.lights.data();
        storage.scene.light_count = 0;
        storage.scene.light_capacity = static_cast<std::uint32_t>(storage.lights.size());

        if (!fill_scene_tables(storage, scene))
        {
            return false;
        }

        storage.stream = {};
        storage.stream.draws = storage.draws.data();
        storage.stream.draw_capacity = static_cast<std::uint32_t>(storage.draws.size());
        storage.stream.instances = storage.instances.empty() ? nullptr : storage.instances.data();
        storage.stream.instance_capacity = sprite_count;
        storage.stream.tiles = storage.tiles.data();
        storage.stream.tile_capacity = static_cast<std::uint32_t>(storage.tiles.size());
        storage.stream.materials = storage.materials.data();
        storage.stream.material_count = storage.scene.material_count;
        return true;
    }

    bool add_sprite(ecs::World& world, const rf::ecs::SpriteRenderer& sprite)
    {
        const ecs::Entity entity = world.create();

        if (entity.is_null())
        {
            std::fprintf(stderr, "rf_perf: world.create failed\n");
            return false;
        }

        const ecs::EStatus added = world.add<rf::ecs::SpriteRenderer>(entity, sprite);

        if (added != ecs::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: world.add failed\n");
            return false;
        }

        return true;
    }

    bool fill_world(ecs::World& world, std::uint32_t count, EScene scene, std::uint32_t& expected)
    {
        const ecs::EStatus registered = world.register_component<rf::ecs::SpriteRenderer>();

        if (registered != ecs::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: register_component failed\n");
            return false;
        }

        const ecs::EStatus built = world.build();

        if (built != ecs::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: world.build failed\n");
            return false;
        }

        if (scene == EScene::Realistic)
        {
            std::vector<rf::ecs::SpriteRenderer> sprites;
            expected = build_realistic(sprites, count);

            for (const rf::ecs::SpriteRenderer& sprite : sprites)
            {
                if (!add_sprite(world, sprite))
                {
                    return false;
                }
            }

            return true;
        }

        expected = expected_draws(count);

        for (std::uint32_t index = 0; index < count; ++index)
        {
            if (!add_sprite(world, sprite_at(index, count)))
            {
                return false;
            }
        }

        return true;
    }

    bool capacities_match(const rf::core::CommandStream& stream, const Capacities& capacities)
    {
        return stream.draw_capacity == capacities.draws &&
               stream.instance_capacity == capacities.instances &&
               stream.tile_capacity == capacities.tiles;
    }

    bool build_checked(const rf::core::RenderScene& scene,
                       rf::core::CommandStream& stream,
                       std::uint32_t threads,
                       std::uint64_t expect_hash,
                       bool check_hash,
                       std::uint32_t expect_draws,
                       const Capacities& capacities)
    {
        rf::core::BuildDesc desc{};
        desc.thread_count = threads;
        const rf::core::EStatus status = rf::core::build_commands(scene, desc, stream);

        if (status != rf::core::EStatus::Ok)
        {
            std::fprintf(stderr,
                         "rf_perf: build_commands threads %u %s\n",
                         threads,
                         status_name(status));
            return false;
        }

        if (!capacities_match(stream, capacities))
        {
            std::fprintf(stderr, "rf_perf: stream capacity changed\n");
            return false;
        }

        if (stream.draw_count != expect_draws || stream.stats.batch_count != stream.draw_count ||
            stream.stats.sprite_count != scene.sprite_count)
        {
            std::fprintf(stderr,
                         "rf_perf: draw_count %u sprites %u\n",
                         stream.draw_count,
                         scene.sprite_count);
            return false;
        }

        if (stream.stats.ranges_used != expected_ranges(threads, scene.sprite_count))
        {
            std::fprintf(stderr,
                         "rf_perf: ranges_used %u threads %u\n",
                         stream.stats.ranges_used,
                         threads);
            return false;
        }

        if (check_hash && stream.command_hash() != expect_hash)
        {
            std::fprintf(stderr, "rf_perf: hash mismatch threads %u\n", threads);
            return false;
        }

        return true;
    }

    double elapsed_ms(Clock::time_point start)
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    double median_of(const std::vector<double>& sorted)
    {
        const std::size_t count = sorted.size();
        const std::size_t mid = count / 2u;

        if (count % 2u == 1u)
        {
            return sorted[mid];
        }

        return (sorted[mid - 1u] + sorted[mid]) * 0.5;
    }

    double percentile_95(const std::vector<double>& sorted)
    {
        const std::size_t count = sorted.size();
        const std::size_t rank = (count * 95u + 99u) / 100u;
        return sorted[rank - 1u];
    }

    bool summarize(std::vector<double>& samples, Timing& timing)
    {
        if (samples.empty())
        {
            return false;
        }

        std::sort(samples.begin(), samples.end());
        timing.median_ms = median_of(samples);
        timing.p95_ms = percentile_95(samples);
        return true;
    }

    bool time_extract(ecs::World& world,
                      rf::core::RenderScene& scene,
                      std::uint32_t sprites,
                      std::uint32_t warmup,
                      std::uint32_t samples,
                      Timing& timing)
    {
        for (std::uint32_t index = 0; index < warmup; ++index)
        {
            const rf::core::EStatus status = rf::ecs::extract(world, scene);

            if (status != rf::core::EStatus::Ok || scene.sprite_count != sprites)
            {
                std::fprintf(stderr, "rf_perf: extract %s\n", status_name(status));
                return false;
            }
        }

        std::vector<double> milliseconds(samples);

        for (std::uint32_t index = 0; index < samples; ++index)
        {
            const Clock::time_point start = Clock::now();
            const rf::core::EStatus status = rf::ecs::extract(world, scene);
            const double ms = elapsed_ms(start);

            if (status != rf::core::EStatus::Ok || scene.sprite_count != sprites)
            {
                std::fprintf(stderr, "rf_perf: extract %s\n", status_name(status));
                return false;
            }

            milliseconds[index] = ms;
        }

        return summarize(milliseconds, timing);
    }

    bool time_builds(const rf::core::RenderScene& scene,
                     rf::core::CommandStream& stream,
                     std::uint32_t threads,
                     std::uint32_t warmup,
                     std::uint32_t samples,
                     std::uint64_t expect_hash,
                     std::uint32_t expect_draws,
                     const Capacities& capacities,
                     Timing& timing)
    {
        for (std::uint32_t index = 0; index < warmup; ++index)
        {
            if (!build_checked(scene, stream, threads, expect_hash, true, expect_draws, capacities))
            {
                return false;
            }
        }

        std::vector<double> milliseconds(samples);

        for (std::uint32_t index = 0; index < samples; ++index)
        {
            const Clock::time_point start = Clock::now();
            rf::core::BuildDesc desc{};
            desc.thread_count = threads;
            const rf::core::EStatus status = rf::core::build_commands(scene, desc, stream);
            const double ms = elapsed_ms(start);

            if (status != rf::core::EStatus::Ok)
            {
                std::fprintf(stderr,
                             "rf_perf: build_commands threads %u %s\n",
                             threads,
                             status_name(status));
                return false;
            }

            if (!capacities_match(stream, capacities) || stream.draw_count != expect_draws ||
                stream.stats.ranges_used != expected_ranges(threads, scene.sprite_count) ||
                stream.command_hash() != expect_hash)
            {
                std::fprintf(stderr, "rf_perf: timed build threads %u diverged\n", threads);
                return false;
            }

            milliseconds[index] = ms;
        }

        return summarize(milliseconds, timing);
    }

    bool display_available()
    {
#if defined(_WIN32)
        return true;
#else
        const char* display = std::getenv("DISPLAY");
        return display != nullptr && display[0] != '\0';
#endif
    }

    bool upload_texel(rf::gl::GlDevice& device,
                      rf::core::TextureHandle handle,
                      const std::uint8_t* pixels)
    {
        rf::core::TextureUpload upload{};
        upload.pixels = pixels;
        upload.width = 1;
        upload.height = 1;
        upload.stride_bytes = 4;
        const rf::core::EStatus status = device.upload_texture(handle, upload);

        if (status != rf::core::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: upload_texture %s\n", status_name(status));
            return false;
        }

        return true;
    }

    bool create_textures(rf::gl::GlDevice& device, std::uint32_t material_count)
    {
        const std::uint8_t white[4] = {255, 255, 255, 255};
        const std::uint8_t flat_normal[4] = {128, 128, 255, 255};

        for (std::uint32_t index = 0; index < material_count; ++index)
        {
            rf::core::TextureDesc desc{};
            desc.width = 1;
            desc.height = 1;
            desc.format = rf::core::ETextureFormat::Rgba8Unorm;
            rf::core::TextureHandle handle{};
            const rf::core::EStatus status = device.create_texture(desc, handle);

            if (status != rf::core::EStatus::Ok || handle.index != index || handle.generation != 1u)
            {
                std::fprintf(stderr, "rf_perf: albedo texture %s\n", status_name(status));
                return false;
            }

            if (!upload_texel(device, handle, white))
            {
                return false;
            }
        }

        for (std::uint32_t index = 0; index < material_count; ++index)
        {
            rf::core::TextureDesc desc{};
            desc.width = 1;
            desc.height = 1;
            desc.format = rf::core::ETextureFormat::Rgba8Normal;
            rf::core::TextureHandle handle{};
            const rf::core::EStatus status = device.create_texture(desc, handle);

            if (status != rf::core::EStatus::Ok || handle.index != material_count + index ||
                handle.generation != 1u)
            {
                std::fprintf(stderr, "rf_perf: normal texture %s\n", status_name(status));
                return false;
            }

            if (!upload_texel(device, handle, flat_normal))
            {
                return false;
            }
        }

        return true;
    }

    void copy_text(char* dest, std::size_t dest_size, const char* text)
    {
        if (dest_size == 0)
        {
            return;
        }

        if (text == nullptr)
        {
            dest[0] = '\0';
            return;
        }

        std::snprintf(dest, dest_size, "%s", text);
    }

    bool time_submit(rf::core::CommandStream& stream,
                     EScene scene,
                     std::uint32_t sprites,
                     std::uint32_t warmup,
                     std::uint32_t samples,
                     std::uint64_t expect_hash,
                     Timing& timing,
                     char* renderer,
                     std::size_t renderer_size)
    {
        rf::platform::GlContext context;
        rf::platform::GlContextDesc context_desc{};
        context_desc.major = 4;
        context_desc.minor = 1;
        context_desc.core_profile = true;
        context_desc.debug = false;
        context_desc.offscreen = true;
        context_desc.offscreen_width = k_viewport_width;
        context_desc.offscreen_height = k_viewport_height;
        const rf::core::EStatus created = context.create(nullptr, context_desc);

        if (created != rf::core::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: context %s\n", status_name(created));
            return false;
        }

        const rf::core::EStatus current = context.make_current();

        if (current != rf::core::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: make_current %s\n", status_name(current));
            return false;
        }

        const rf::core::EStatus loaded = rf::gl::load_functions();

        if (loaded != rf::core::EStatus::Ok || rf::gl::glGetString == nullptr)
        {
            std::fprintf(stderr, "rf_perf: load_functions %s\n", status_name(loaded));
            return false;
        }

        const auto* renderer_text = reinterpret_cast<const char*>(rf::gl::glGetString(k_renderer));
        copy_text(renderer, renderer_size, renderer_text);

        const std::uint32_t material_count = scene_materials(scene);
        const std::uint32_t pipelines = scene_pipelines(scene);
        rf::gl::GlDevice device;
        rf::gl::GlDeviceDesc device_desc{};
        device_desc.frames_in_flight = 2;
        device_desc.instance_capacity = sprites;
        device_desc.texture_capacity = material_count * 2u;
        device_desc.buffer_capacity = 1;
        device_desc.pipeline_capacity = pipelines;
        const rf::core::EStatus inited = device.init(device_desc);

        if (inited != rf::core::EStatus::Ok)
        {
            std::fprintf(stderr, "rf_perf: device init %s\n", status_name(inited));
            return false;
        }

        if (!create_textures(device, material_count))
        {
            return false;
        }

        rf::core::PipelineDesc pipeline_desc{};
        pipeline_desc.blend = rf::core::EBlendMode::Opaque;
        rf::core::PipelineHandle pipeline{};
        const rf::core::EStatus pipeline_status = device.create_pipeline(pipeline_desc, pipeline);

        if (pipeline_status != rf::core::EStatus::Ok || pipeline.index != 0u ||
            pipeline.generation != 1u)
        {
            std::fprintf(stderr, "rf_perf: pipeline %s\n", status_name(pipeline_status));
            return false;
        }

        if (pipelines > 1u)
        {
            pipeline_desc.blend = rf::core::EBlendMode::Alpha;
            const rf::core::EStatus alpha_status = device.create_pipeline(pipeline_desc, pipeline);

            if (alpha_status != rf::core::EStatus::Ok || pipeline.index != 1u ||
                pipeline.generation != 1u)
            {
                std::fprintf(stderr, "rf_perf: pipeline %s\n", status_name(alpha_status));
                return false;
            }
        }

        const std::uint64_t before = stream.command_hash();

        if (before != expect_hash)
        {
            std::fprintf(stderr, "rf_perf: hash changed before submit\n");
            return false;
        }

        std::uint64_t epoch = 0;

        auto submit_frame = [&](bool measure, double& out_ms) -> bool
        {
            if (epoch >= device_desc.frames_in_flight)
            {
                const rf::core::EStatus closed =
                    device.end_frame(epoch - device_desc.frames_in_flight);

                if (closed != rf::core::EStatus::Ok)
                {
                    std::fprintf(stderr, "rf_perf: end_frame %s\n", status_name(closed));
                    return false;
                }
            }

            const rf::core::EStatus begun = device.begin_frame(epoch);

            if (begun != rf::core::EStatus::Ok)
            {
                std::fprintf(stderr, "rf_perf: begin_frame %s\n", status_name(begun));
                return false;
            }

            const Clock::time_point start = Clock::now();
            const rf::core::EStatus status = device.submit(stream);
            const double ms = elapsed_ms(start);

            if (status != rf::core::EStatus::Ok || stream.command_hash() != expect_hash)
            {
                std::fprintf(stderr, "rf_perf: submit %s\n", status_name(status));
                return false;
            }

            if (measure)
            {
                out_ms = ms;
            }

            ++epoch;
            return true;
        };

        for (std::uint32_t index = 0; index < warmup; ++index)
        {
            double ignored = 0.0;

            if (!submit_frame(false, ignored))
            {
                return false;
            }
        }

        std::vector<double> milliseconds(samples);

        for (std::uint32_t index = 0; index < samples; ++index)
        {
            if (!submit_frame(true, milliseconds[index]))
            {
                return false;
            }
        }

        return summarize(milliseconds, timing);
    }

    void read_host(char* dest, std::size_t dest_size)
    {
        if (dest_size == 0)
        {
            return;
        }

        dest[0] = '\0';

#if defined(_WIN32)
        // getenv is C4996, and /WX turns that into C2220.
        char name[256];
        const DWORD written =
            GetEnvironmentVariableA("COMPUTERNAME", name, static_cast<DWORD>(sizeof(name)));

        if (written == 0 || written >= static_cast<DWORD>(sizeof(name)))
        {
            copy_text(dest, dest_size, "unknown");
            return;
        }

        copy_text(dest, dest_size, name);
#else

        if (gethostname(dest, dest_size) != 0)
        {
            copy_text(dest, dest_size, "unknown");
            return;
        }

        dest[dest_size - 1u] = '\0';
#endif
    }

    void read_cpu_model(char* dest, std::size_t dest_size)
    {
        copy_text(dest, dest_size, "unknown");

#if !defined(_WIN32)
        FILE* file = std::fopen("/proc/cpuinfo", "r");

        if (file == nullptr)
        {
            return;
        }

        char line[512];

        while (std::fgets(line, static_cast<int>(sizeof(line)), file) != nullptr)
        {
            if (std::strncmp(line, "model name", 10) != 0)
            {
                continue;
            }

            const char* colon = std::strchr(line, ':');

            if (colon == nullptr)
            {
                continue;
            }

            ++colon;

            while (*colon == ' ' || *colon == '\t')
            {
                ++colon;
            }

            copy_text(dest, dest_size, colon);
            std::size_t length = std::strlen(dest);

            while (length > 0 && (dest[length - 1u] == '\n' || dest[length - 1u] == '\r'))
            {
                dest[length - 1u] = '\0';
                --length;
            }

            break;
        }

        std::fclose(file);
#endif
    }

    void print_ms(const char* median_key, const char* p95_key, const Timing& timing)
    {
        std::printf("%s %.4f\n", median_key, timing.median_ms);
        std::printf("%s %.4f\n", p95_key, timing.p95_ms);
    }

    unsigned machine_cores()
    {
        return std::thread::hardware_concurrency();
    }

    std::uint32_t default_threads(unsigned cores)
    {
        if (cores == 0u)
        {
            return 1u;
        }

        return static_cast<std::uint32_t>(cores);
    }

    bool time_one_build(const rf::core::RenderScene& scene,
                        rf::core::CommandStream& stream,
                        std::uint32_t threads,
                        const Options& options,
                        std::uint64_t hash,
                        std::uint32_t expect_draws,
                        const Capacities& capacities,
                        Timing& timing)
    {
        return time_builds(scene,
                           stream,
                           threads,
                           options.warmup,
                           options.samples,
                           hash,
                           expect_draws,
                           capacities,
                           timing);
    }

    int run_scene(const Options& options, EScene scene, unsigned cores, std::uint32_t threads)
    {
        if (options.sprites > std::numeric_limits<std::uint32_t>::max() - 1u)
        {
            std::fprintf(stderr, "rf_perf: sprite count does not fit the world\n");
            return 1;
        }

        Storage storage;

        if (!prepare_storage(storage, options.sprites, scene))
        {
            return 1;
        }

        ecs::WorldConfig config{};
        config.thread_count = 1;
        config.max_entities = options.sprites + 1u;
        ecs::World world(config);
        std::uint32_t expect_draws = 0;

        if (!fill_world(world, options.sprites, scene, expect_draws))
        {
            return 1;
        }

        const rf::core::EStatus extracted = rf::ecs::extract(world, storage.scene);

        if (extracted != rf::core::EStatus::Ok || storage.scene.sprite_count != options.sprites)
        {
            std::fprintf(stderr, "rf_perf: extract %s\n", status_name(extracted));
            return 1;
        }

        const Capacities capacities{storage.stream.draw_capacity,
                                    storage.stream.instance_capacity,
                                    storage.stream.tile_capacity};

        if (!build_checked(storage.scene, storage.stream, 1u, 0, false, expect_draws, capacities))
        {
            return 1;
        }

        const std::uint64_t hash = storage.stream.command_hash();
        const std::uint32_t draw_count = storage.stream.draw_count;
        const std::uint32_t clipped = storage.stream.stats.clipped_lights;
        const std::uint32_t ranges_1 = storage.stream.stats.ranges_used;

        if (!build_checked(storage.scene,
                           storage.stream,
                           threads,
                           hash,
                           true,
                           expect_draws,
                           capacities))
        {
            return 1;
        }

        const std::uint32_t ranges_n = storage.stream.stats.ranges_used;
        std::uint32_t ranges_4 = ranges_n;
        std::uint32_t ranges_8 = ranges_n;

        if (threads != 4u &&
            !build_checked(storage.scene, storage.stream, 4u, hash, true, expect_draws, capacities))
        {
            return 1;
        }

        if (threads != 4u)
        {
            ranges_4 = storage.stream.stats.ranges_used;
        }

        if (threads != 8u &&
            !build_checked(storage.scene, storage.stream, 8u, hash, true, expect_draws, capacities))
        {
            return 1;
        }

        if (threads != 8u)
        {
            ranges_8 = storage.stream.stats.ranges_used;
        }

        Timing extract_timing{};

        if (!time_extract(world,
                          storage.scene,
                          options.sprites,
                          options.warmup,
                          options.samples,
                          extract_timing))
        {
            return 1;
        }

        Timing build_1{};

        if (!time_one_build(storage.scene,
                            storage.stream,
                            1u,
                            options,
                            hash,
                            expect_draws,
                            capacities,
                            build_1))
        {
            return 1;
        }

        Timing build_n{};

        if (!time_one_build(storage.scene,
                            storage.stream,
                            threads,
                            options,
                            hash,
                            expect_draws,
                            capacities,
                            build_n))
        {
            return 1;
        }

        Timing build_4 = build_n;

        if (threads != 4u && !time_one_build(storage.scene,
                                             storage.stream,
                                             4u,
                                             options,
                                             hash,
                                             expect_draws,
                                             capacities,
                                             build_4))
        {
            return 1;
        }

        Timing build_8 = build_n;

        if (threads != 8u && !time_one_build(storage.scene,
                                             storage.stream,
                                             8u,
                                             options,
                                             hash,
                                             expect_draws,
                                             capacities,
                                             build_8))
        {
            return 1;
        }

        if (!build_checked(storage.scene, storage.stream, 1u, hash, true, expect_draws, capacities))
        {
            return 1;
        }

        Timing submit_timing{};
        char renderer[256];
        copy_text(renderer, sizeof(renderer), "skipped");
        bool submit_ran = false;

        if (display_available())
        {
            storage.stream.materials = storage.materials.data();
            storage.stream.material_count = storage.scene.material_count;

            if (!time_submit(storage.stream,
                             scene,
                             options.sprites,
                             options.submit_warmup,
                             options.submit_samples,
                             hash,
                             submit_timing,
                             renderer,
                             sizeof(renderer)))
            {
                return 1;
            }

            submit_ran = true;
        }

        if (!capacities_match(storage.stream, capacities) || storage.stream.command_hash() != hash)
        {
            std::fprintf(stderr, "rf_perf: stream changed after submit\n");
            return 1;
        }

        char host[256];
        char cpu_model[256];
        read_host(host, sizeof(host));
        read_cpu_model(cpu_model, sizeof(cpu_model));
        const bool llvmpipe = std::strstr(renderer, "llvmpipe") != nullptr;
        const int gpu_budget_applies = submit_ran && !llvmpipe ? 1 : 0;

        std::printf("rf_perf\n");
        std::printf("scene %s\n", scene_name(scene));
        std::printf("host %s\n", host);
        std::printf("cpu_count %u\n", cores);
        std::printf("cpu_model %s\n", cpu_model);
        std::printf("sprites %u\n", options.sprites);
        std::printf("materials %u\n", scene_materials(scene));
        std::printf("pipelines %u\n", scene_pipelines(scene));
        std::printf("layers %u\n", scene_layers(scene));
        std::printf("point_lights %u\n", k_point_lights);
        std::printf("directional_lights 1\n");
        std::printf("viewport %u %u\n", k_viewport_width, k_viewport_height);
        std::printf("warmup %u\n", options.warmup);
        std::printf("samples %u\n", options.samples);
        std::printf("submit_warmup %u\n", options.submit_warmup);
        std::printf("submit_samples %u\n", options.submit_samples);
        std::printf("draw_count %u\n", draw_count);
        std::printf("clipped_lights %u\n", clipped);
        std::printf("ranges_used_1 %u\n", ranges_1);
        std::printf("ranges_used_4 %u\n", ranges_4);
        std::printf("ranges_used_8 %u\n", ranges_8);
        std::printf("ranges_used_n %u\n", ranges_n);
        std::printf("command_hash %016llx\n", static_cast<unsigned long long>(hash));
        std::printf("hash_match 1\n");
        std::printf("capacity_stable 1\n");
        print_ms("extract_median_ms", "extract_p95_ms", extract_timing);
        print_ms("build_1_median_ms", "build_1_p95_ms", build_1);
        print_ms("build_4_median_ms", "build_4_p95_ms", build_4);
        print_ms("build_8_median_ms", "build_8_p95_ms", build_8);
        std::printf("build_n_threads %u\n", threads);
        print_ms("build_n_median_ms", "build_n_p95_ms", build_n);

        if (!display_available())
        {
            std::printf("submit_skipped no_display\n");
        }
        else
        {
            print_ms("submit_median_ms", "submit_p95_ms", submit_timing);
            std::printf("submit_hash_unchanged 1\n");
        }

        std::printf("renderer %s\n", renderer);
        std::printf("meaningful_times cpu\n");
        std::printf("gpu_budget_applies %d\n", gpu_budget_applies);
        return 0;
    }
} // namespace

int main(int argc, char** argv)
{
    Options options;

    if (!parse_options(argc, argv, options))
    {
        if (argc > 1 && (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0))
        {
            return 0;
        }

        return 2;
    }

    const unsigned cores = machine_cores();
    const std::uint32_t threads = options.threads_set ? options.threads : default_threads(cores);
    int status = 0;

    if (options.scene == EScene::Best || options.scene == EScene::Both)
    {
        status |= run_scene(options, EScene::Best, cores, threads);
    }

    if (options.scene == EScene::Realistic || options.scene == EScene::Both)
    {
        status |= run_scene(options, EScene::Realistic, cores, threads);
    }

    if (options.scene == EScene::Both && status == 0)
    {
        std::printf("scenes_reported best realistic\n");
    }

    return status == 0 ? 0 : 1;
}
