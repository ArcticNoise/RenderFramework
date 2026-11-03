#include <ecs/SystemContext.hpp>
#include <ecs/World.hpp>

#include <rf/ecs/extract.hpp>
#include <rf/ecs/extract_sprites.hpp>
#include <rf/ecs/scene_binding.hpp>

namespace rf::ecs
{
    void ExtractSprites::update(::ecs::SystemContext& ctx)
    {
        const SceneBinding* binding = ctx.world().singleton<SceneBinding>();

        if (binding == nullptr || binding->scene == nullptr)
        {
            return;
        }

        static_cast<void>(extract(ctx.world(), *binding->scene));
    }
} // namespace rf::ecs
