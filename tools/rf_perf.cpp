#include <ecs/World.hpp>
#include <ecs/WorldConfig.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/build_commands.hpp>
#include <rf/core/build_desc.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/material_desc.hpp>
#include <rf/core/material_handle.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_instance.hpp>
#include <rf/core/texture_handle.hpp>
#include <rf/ecs/extract.hpp>
#include <rf/ecs/sprite_renderer.hpp>
#include <string>
#include <sys/resource.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <vector>

namespace
{
    constexpr std::uint32_t k_sprite_count = 100000;
    constexpr std::uint32_t k_material_count = 8;
    constexpr std::uint32_t k_columns = 400;

    struct Clock
    {
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

        double ms() const
        {
            const auto elapsed = std::chrono::steady_clock::now() - start;
            return std::chrono::duration<double, std::milli>(elapsed).count();
        }
    };

    struct Faults
    {
        long minor = 0;
        long voluntary = 0;
        long involuntary = 0;
    };

    bool parse_u32(const char* text, std::uint32_t& out)
    {
        if (text == nullptr || text[0] == '\0')
        {
            return false;
        }

        char* end = nullptr;
        const unsigned long value = std::strtoul(text, &end, 10);

        if (end == text || *end != '\0' || value > 1000000ul)
        {
            return false;
        }

        out = static_cast<std::uint32_t>(value);
        return true;
    }

    double median_of(std::vector<double> values)
    {
        std::sort(values.begin(), values.end());
        const std::size_t count = values.size();
        const std::size_t mid = count / 2;

        if ((count % 2u) == 1u)
        {
            return values[mid];
        }

        return 0.5 * (values[mid - 1] + values[mid]);
    }

    double min_of(const std::vector<double>& values)
    {
        return *std::min_element(values.begin(), values.end());
    }

    double max_of(const std::vector<double>& values)
    {
        return *std::max_element(values.begin(), values.end());
    }

    Faults faults_now()
    {
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        Faults faults;
        faults.minor = usage.ru_minflt;
        faults.voluntary = usage.ru_nvcsw;
        faults.involuntary = usage.ru_nivcsw;
        return faults;
    }

    Faults faults_delta(const Faults& before, const Faults& after)
    {
        Faults delta;
        delta.minor = after.minor - before.minor;
        delta.voluntary = after.voluntary - before.voluntary;
        delta.involuntary = after.involuntary - before.involuntary;
        return delta;
    }

    std::string cpu_model()
    {
        std::ifstream cpuinfo("/proc/cpuinfo");
        std::string line;

        while (std::getline(cpuinfo, line))
        {
            const std::string prefix = "model name";

            if (line.compare(0, prefix.size(), prefix) != 0)
            {
                continue;
            }

            const std::size_t colon = line.find(':');

            if (colon == std::string::npos)
            {
                continue;
            }

            std::size_t start = colon + 1;

            while (start < line.size() && line[start] == ' ')
            {
                ++start;
            }

            return line.substr(start);
        }

        return "unknown";
    }

    rf::core::Camera budget_camera()
    {
        rf::core::Camera camera{};
        camera.center_x = 0.0f;
        camera.center_y = 0.0f;
        camera.half_extent_y = 540.0f;
        camera.aspect = 1920.0f / 1080.0f;
        camera.viewport_x = 0;
        camera.viewport_y = 0;
        camera.viewport_width = 1920;
        camera.viewport_height = 1080;
        camera.clear_r = 0.0f;
        camera.clear_g = 0.0f;
        camera.clear_b = 0.0f;
        camera.clear_a = 0.0f;
        return camera;
    }

    rf::ecs::SpriteRenderer sprite_for(std::uint32_t index)
    {
        rf::ecs::SpriteRenderer sprite{};
        sprite.x = static_cast<float>(index % k_columns) * 4.0f - 800.0f;
        sprite.y = static_cast<float>(index / k_columns) * 4.0f - 500.0f;
        sprite.rotation = 0.15f + static_cast<float>(index % 64u) * 0.002f;
        sprite.scale_x = 1.0f;
        sprite.scale_y = 1.0f;
        sprite.width = 2.0f;
        sprite.height = 2.0f;
        sprite.uv_rect[0] = 0.0f;
        sprite.uv_rect[1] = 0.0f;
        sprite.uv_rect[2] = 1.0f;
        sprite.uv_rect[3] = 1.0f;
        sprite.color[0] = 1.0f;
        sprite.color[1] = 1.0f;
        sprite.color[2] = 1.0f;
        sprite.color[3] = 1.0f;
        sprite.layer = 0;
        sprite.material = rf::core::MaterialHandle{index % k_material_count, 1};
        return sprite;
    }

    void print_sample(const char* name, const std::vector<double>& values)
    {
        std::printf("%s median_ms=%.4f min_ms=%.4f max_ms=%.4f samples=%zu\n",
                    name,
                    median_of(values),
                    min_of(values),
                    max_of(values),
                    values.size());
    }

    int fail(const char* message)
    {
        std::fprintf(stderr, "rf_perf: %s\n", message);
        return 1;
    }
} // namespace

int main(int argc, char** argv)
{
    std::uint32_t warmup = 10;
    std::uint32_t samples = 50;

    for (int index = 1; index < argc; ++index)
    {
        const char* arg = argv[index];

        if (std::strcmp(arg, "--warmup") == 0)
        {
            if (index + 1 >= argc || !parse_u32(argv[index + 1], warmup))
            {
                return fail("bad --warmup");
            }

            ++index;
            continue;
        }

        if (std::strcmp(arg, "--samples") == 0)
        {
            if (index + 1 >= argc || !parse_u32(argv[index + 1], samples) || samples == 0)
            {
                return fail("bad --samples");
            }

            ++index;
            continue;
        }

        return fail("unknown argument");
    }

    utsname host{};
    uname(&host);
    std::printf("host sysname=%s release=%s machine=%s cores=%ld cpu=%s\n",
                host.sysname,
                host.release,
                host.machine,
                sysconf(_SC_NPROCESSORS_ONLN),
                cpu_model().c_str());
    std::printf(
        "scene sprites=%u materials=%u point_lights=0 directional_lights=0 viewport=1920x1080\n",
        k_sprite_count,
        k_material_count);
    std::printf("protocol warmup=%u samples=%u\n", warmup, samples);

    std::vector<rf::core::MaterialDesc> materials(k_material_count);
    std::vector<rf::core::SpriteInstance> sprites(k_sprite_count);
    std::vector<rf::core::DrawSpritesCommand> draws(k_material_count);
    std::vector<rf::core::GpuSpriteInstance> instances(k_sprite_count);

    for (std::uint32_t index = 0; index < k_material_count; ++index)
    {
        rf::core::MaterialDesc& desc = materials[index];
        desc.albedo = rf::core::TextureHandle{1, 1};
        desc.normal = rf::core::TextureHandle{2, 1};
        desc.blend = rf::core::EBlendMode::Opaque;
        desc.alpha_cutoff = 0.0f;
    }

    rf::core::RenderScene scene{};
    scene.camera = budget_camera();
    scene.sprites = sprites.data();
    scene.sprite_capacity = k_sprite_count;
    scene.materials = materials.data();
    scene.material_count = k_material_count;
    scene.material_capacity = k_material_count;

    ecs::WorldConfig config{};
    config.thread_count = 1;
    ecs::World world(config);

    if (world.register_component<rf::ecs::SpriteRenderer>() != ecs::EStatus::Ok)
    {
        return fail("component registration failed");
    }

    if (world.build() != ecs::EStatus::Ok)
    {
        return fail("world build failed");
    }

    for (std::uint32_t index = 0; index < k_sprite_count; ++index)
    {
        const ecs::Entity entity = world.create();

        if (entity.is_null())
        {
            return fail("entity create failed");
        }

        if (world.add<rf::ecs::SpriteRenderer>(entity, sprite_for(index)) != ecs::EStatus::Ok)
        {
            return fail("sprite add failed");
        }
    }

    if (rf::ecs::extract(world, scene) != rf::core::EStatus::Ok ||
        scene.sprite_count != k_sprite_count)
    {
        return fail("setup extract failed");
    }

    rf::core::CommandStream stream{};
    stream.draws = draws.data();
    stream.draw_capacity = static_cast<std::uint32_t>(draws.size());
    stream.instances = instances.data();
    stream.instance_capacity = k_sprite_count;

    const rf::core::BuildDesc one{1};
    const Faults before_first = faults_now();
    const rf::core::EStatus first_status = rf::core::build_commands(scene, one, stream);
    const Faults after_first = faults_now();

    if (first_status != rf::core::EStatus::Ok)
    {
        return fail("first build failed");
    }

    const Faults before_second = faults_now();
    const rf::core::EStatus second_status = rf::core::build_commands(scene, one, stream);
    const Faults after_second = faults_now();

    if (second_status != rf::core::EStatus::Ok)
    {
        return fail("second build failed");
    }

    const Faults first_faults = faults_delta(before_first, after_first);
    const Faults second_faults = faults_delta(before_second, after_second);
    std::printf("faults_first_build minor=%ld voluntary_cs=%ld involuntary_cs=%ld\n",
                first_faults.minor,
                first_faults.voluntary,
                first_faults.involuntary);
    std::printf("faults_second_build minor=%ld voluntary_cs=%ld involuntary_cs=%ld\n",
                second_faults.minor,
                second_faults.voluntary,
                second_faults.involuntary);
    std::printf("steady_counts sprites=%u batches=%u ranges_used=%u\n",
                stream.stats.sprite_count,
                stream.stats.batch_count,
                stream.stats.ranges_used);

    std::vector<std::uint8_t> bandwidth_src(static_cast<std::size_t>(8u) << 20, 1);
    std::vector<std::uint8_t> bandwidth_dst(bandwidth_src.size());

    for (int warm = 0; warm < 5; ++warm)
    {
        std::memcpy(bandwidth_dst.data(), bandwidth_src.data(), bandwidth_src.size());
    }

    Clock bandwidth_clock;
    constexpr int k_bandwidth_reps = 20;

    for (int rep = 0; rep < k_bandwidth_reps; ++rep)
    {
        std::memcpy(bandwidth_dst.data(), bandwidth_src.data(), bandwidth_src.size());
    }

    const double bandwidth_ms = bandwidth_clock.ms();
    const double gigabytes =
        (static_cast<double>(bandwidth_src.size()) * k_bandwidth_reps) / (1024.0 * 1024.0 * 1024.0);
    std::printf("memcpy_8MiB_x%d ms=%.4f read_GBps=%.2f sink=%u\n",
                k_bandwidth_reps,
                bandwidth_ms,
                gigabytes / (bandwidth_ms / 1000.0),
                static_cast<unsigned>(bandwidth_dst[0]));

    std::vector<double> extract_ms;
    extract_ms.reserve(samples);

    for (std::uint32_t index = 0; index < warmup; ++index)
    {
        if (rf::ecs::extract(world, scene) != rf::core::EStatus::Ok)
        {
            return fail("extract warmup failed");
        }
    }

    for (std::uint32_t index = 0; index < samples; ++index)
    {
        Clock clock;

        if (rf::ecs::extract(world, scene) != rf::core::EStatus::Ok)
        {
            return fail("extract failed");
        }

        extract_ms.push_back(clock.ms());
    }

    if (scene.sprite_count != k_sprite_count)
    {
        return fail("extract sprite_count mismatch");
    }

    print_sample("extract", extract_ms);

    const std::uint32_t thread_counts[] = {1u, 4u, 8u};
    std::uint64_t reference_hash = 0;
    bool have_reference = false;

    for (const std::uint32_t threads : thread_counts)
    {
        const rf::core::BuildDesc desc{threads};
        std::vector<double> build_ms;
        build_ms.reserve(samples);
        std::uint64_t hash = 0;

        for (std::uint32_t index = 0; index < warmup; ++index)
        {
            if (rf::core::build_commands(scene, desc, stream) != rf::core::EStatus::Ok)
            {
                return fail("build warmup failed");
            }
        }

        for (std::uint32_t index = 0; index < samples; ++index)
        {
            Clock clock;
            const rf::core::EStatus status = rf::core::build_commands(scene, desc, stream);
            const double elapsed = clock.ms();

            if (status != rf::core::EStatus::Ok)
            {
                return fail("build failed");
            }

            if (stream.stats.sprite_count != k_sprite_count ||
                stream.stats.batch_count != k_material_count)
            {
                return fail("build counts mismatch");
            }

            const std::uint32_t expected_ranges =
                threads < k_sprite_count ? threads : k_sprite_count;

            if (stream.stats.ranges_used != expected_ranges)
            {
                return fail("ranges_used mismatch");
            }

            hash = stream.command_hash();

            if (have_reference && hash != reference_hash)
            {
                return fail("command_hash diverged");
            }

            build_ms.push_back(elapsed);
        }

        if (!have_reference)
        {
            reference_hash = hash;
            have_reference = true;
        }

        char label[64];
        std::snprintf(label, sizeof(label), "build_threads_%u", threads);
        print_sample(label, build_ms);
        std::printf("build_threads_%u hash=%016llx\n",
                    threads,
                    static_cast<unsigned long long>(hash));
    }

    std::printf("command_hash_match=yes\n");
    return 0;
}
