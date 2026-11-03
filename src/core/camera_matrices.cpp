#include <rf/core/camera.hpp>
#include <rf/core/camera_matrices.hpp>

namespace rf::core
{
    EStatus camera_matrices(const Camera& camera, CameraMatrices& out)
    {
        if (camera.aspect == 0.0f)
        {
            return EStatus::InvalidArgument;
        }

        if (camera.half_extent_y == 0.0f)
        {
            return EStatus::InvalidArgument;
        }

        if (camera.viewport_width == 0 || camera.viewport_height == 0)
        {
            return EStatus::InvalidArgument;
        }

        const float half_x = camera.half_extent_y * camera.aspect;
        CameraMatrices matrices{};
        matrices.clip[0] = 1.0f / half_x;
        matrices.clip[5] = 1.0f / camera.half_extent_y;
        matrices.clip[10] = -1.0f;
        matrices.clip[12] = -camera.center_x / half_x;
        matrices.clip[13] = -camera.center_y / camera.half_extent_y;
        matrices.clip[15] = 1.0f;
        out = matrices;
        return EStatus::Ok;
    }
} // namespace rf::core
