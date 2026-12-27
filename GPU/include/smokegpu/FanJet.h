#pragma once

namespace smoke::gpu {

/// How the jet of a SmokeFan is made. The defaults are the rule of the CPU solver, which smoke_gpu_compare needs; the
/// building window switches the options on. Only on the GPU.
struct FanJet {
    /// blockedBySolids looks from the middle of the fan. The CPU rule looks from the matching point of its face, which
    /// for a wide jet beside a wall lies inside the wall, so that a part of the jet does not blow.
    bool  seenFromMiddle = false;
    /// The air at the rim reaches its speed (1 + rimBoost) times as fast as in the middle; 0 = the same everywhere.
    float rimBoost = 0.0f;
};

} // namespace smoke::gpu
