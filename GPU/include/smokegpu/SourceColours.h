#pragma once

#include "smoke/SmokeParams.h"

#include <array>

namespace smoke::gpu {

/// Own colour for the smoke of every source (D32, only on the GPU). It is only a look: velocity, density and
/// temperature do not depend on it. The colour is carried by the flow like the density, so smoke that has already left
/// a source keeps its colour, and where smoke of two sources meets, the colours mix in proportion to the amounts.
struct SourceColours {
    bool enabled = false;  ///< off: one colour for all smoke, no extra memory or time
    /// Red, green, blue in 0..1. Index 0 is SmokeParams::source, index n is extraSources[n - 1].
    std::array<std::array<float, 3>, kMaxSources> rgb{{{0.90f, 0.12f, 0.10f}, {0.10f, 0.30f, 0.95f},
                                                       {0.10f, 0.75f, 0.20f}, {0.95f, 0.75f, 0.08f},
                                                       {0.65f, 0.15f, 0.85f}, {0.05f, 0.75f, 0.80f},
                                                       {0.95f, 0.45f, 0.05f}, {0.90f, 0.90f, 0.92f}}};
};

} // namespace smoke::gpu
