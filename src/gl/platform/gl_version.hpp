#pragma once

#include <rf/core/EStatus.hpp>

namespace rf::platform
{
    // The calling thread already has a context current.
    rf::core::EStatus gl_context_version_ok(int requested_major, int requested_minor);
} // namespace rf::platform
