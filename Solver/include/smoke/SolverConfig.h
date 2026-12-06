#pragma once

#include "smoke/GridSize.h"
#include "smoke/SmokeParams.h"

namespace smoke {

/// Which implementation of the stages is used:
///   Serial: single-threaded execution (reference)
///   CpuParallel: multi-threaded CPU execution (D18, D19; OpenMP threads since D26); bit-identical to Serial
///                for any thread count. Without OpenMP in the build it runs on one thread.
enum class Backend { Serial, CpuParallel };

/// How expensive a barrier of the CpuParallel backend is expected to be (decision D20):
///   Spin   waiting threads busy-wait: a barrier answers in well under a microsecond;
///   Block  waiting threads sleep in the operating system: a barrier costs microseconds, so the Jacobi
///          wavefront picks a schedule with fewer barriers (stages/JacobiWavefront.cpp, chooseShape).
/// D26: the waiting itself is done by the OpenMP runtime, and the runtime reads its wait policy from the
/// environment when the program starts: OMP_WAIT_POLICY=active (spin), passive (sleep), or unset (libgomp:
/// spin for a short time, then sleep). This field only tells the solver which one to plan for.
/// Changes only the speed and the CPI, never the result.
enum class ThreadWait { Spin, Block };

struct SolverConfig {
    GridSize    grid;                      // default 64x64x64
    SmokeParams params;
    Backend     backend = Backend::Serial;
    int         threads = 0;               // 0 = auto (one per physical core) when CpuParallel is selected
                                           // (D26: the size of the OpenMP team, num_threads)
    /// Jacobi iterations per wave of the temporal-blocking schedule (D19, stages/JacobiWavefront.cpp);
    /// 0 = automatic. Changes only the speed, never the result.
    int         jacobiWaveDepth = 0;
    /// Planes each iteration of a wave advances between two barriers (D19); 0 = automatic. Speed only.
    int         jacobiPlanesPerTick = 0;
    ThreadWait  threadWait = ThreadWait::Spin;  // D20, see above
};

} // namespace smoke
