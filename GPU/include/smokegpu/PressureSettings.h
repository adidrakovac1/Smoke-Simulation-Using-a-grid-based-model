#pragma once

namespace smoke::gpu {

/// How the GPU solves the pressure equation. The CPU solver has no multigrid and its SmokeParams are not changed
/// (D28), so this choice belongs to GpuSolver.
enum class PressureMethod {
    FromParams,  ///< Jacobi or red-black SOR, as SmokeParams says: the same method as on the CPU (default)
    Multigrid    ///< D30; warmStartPressure of SmokeParams still applies, jacobiIterations and sorOmega do not
};

struct PressureSettings {
    PressureMethod method = PressureMethod::FromParams;
    /// Red-black SOR: do not relax cells inside obstacles (D32). The CPU solver relaxes them, which spoils the pressure
    /// at the walls and loses smoke (GPU/README.md, section 7). false = the rule of the CPU, to compare the two.
    bool sorSkipsSolids = true;
    /// Red-black SOR: one texture per colour and four cells per texel (D36). Same result, faster; false = the older version,
    /// only to compare the two.
    bool packedSor = true;
    // Multigrid only. Chosen by measurement, GPU/README.md, section 6. The building scene uses one cycle.
    int   cycles       = 2;     ///< V-cycles per step
    int   preSmooth    = 0;     ///< red-black iterations before going to the coarser level
    int   postSmooth   = 2;     ///< and after coming back
    int   coarsestSmooth = 4;   ///< red-black iterations on the coarsest level (at most 4 cells per axis)
    float omega        = 1.15f;  ///< over-relaxation of these iterations; 1 = plain Gauss-Seidel
};

/// Result of GpuSolver::measurePressure.
struct PressureMeasurement {
    double ms          = 0.0;  ///< time until the GPU has finished
    double rmsResidual = 0.0;  ///< root mean square of divergence - laplacian(p) over the air cells, each
                               ///< method in its own form of the equation at obstacles (Multigrid.h)
    double maxResidual = 0.0;
};

} // namespace smoke::gpu
