#pragma once

#include <rf/core/EStatus.hpp>

namespace rf::core
{
    struct Camera;

    struct CameraMatrices
    {
        float clip[16];
    };

    EStatus camera_matrices(const Camera& camera, CameraMatrices& out);
} // namespace rf::core
