#pragma once

namespace smoke::gpu {

/// How GpuSolver measures the parts of a step.
enum class StageTiming {
    Off,      ///< not at all
    Queries,  ///< GPU timer queries; never waits (default). The parts can overlap, so their sum can be more than the step.
    Wait      ///< waits for the GPU after every part. The parts do not overlap, but the step is slower. Only for measuring.
};

} // namespace smoke::gpu
