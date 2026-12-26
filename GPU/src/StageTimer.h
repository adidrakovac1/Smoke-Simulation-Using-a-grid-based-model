#pragma once

#include "smoke/StepTimings.h"
#include "smokegpu/StageTiming.h"

#include <glad/glad.h>

#include <array>
#include <chrono>

namespace smoke::gpu {

/// GPU time of the parts of a step (GL_TIME_ELAPSED). The CPU only records commands, so its own clock would
/// measure the wrong thing. Results arrive a few steps later; they are read only when ready, so measuring never
/// makes the CPU wait for the GPU. Only one GL_TIME_ELAPSED query can be active in a program at a time.
/// On the Apple M4 these times overlap and their sum is about twice the step (GPU-006); StageTiming::Wait is for that.
class StageTimer {
public:
    enum Part { Sources, Forces, AdvectVelocity, Divergence, Pressure, Gradient, AdvectScalars, PartCount };

    StageTimer() {
        for (Set& s : sets_) glGenQueries(PartCount, s.queries.data());
    }
    ~StageTimer() {
        for (Set& s : sets_) glDeleteQueries(PartCount, s.queries.data());
    }
    StageTimer(const StageTimer&)            = delete;
    StageTimer& operator=(const StageTimer&) = delete;

    /// Starts a step. When the results of the oldest set are still not ready, this step is not measured.
    void beginStep(int pressureIterations) {
        waiting_ = mode == StageTiming::Wait;
        if (waiting_) {
            waitIterations_ = pressureIterations;
            glFinish();
            last_ = Clock::now();
        }
        if (mode != StageTiming::Queries) return;
        collect();
        active_ = !sets_[next_].pending;
        if (active_) sets_[next_].iterations = pressureIterations;
    }
    void begin(Part part) {
        if (active_) glBeginQuery(GL_TIME_ELAPSED, sets_[next_].queries[part]);
    }
    void end(Part part) {
        if (active_) glEndQuery(GL_TIME_ELAPSED);
        if (!waiting_) return;
        glFinish();
        const Clock::time_point now = Clock::now();
        waited_[part] = std::chrono::duration<double, std::milli>(now - last_).count();
        last_ = now;
    }
    void endStep() {
        if (waiting_) store(waited_, waitIterations_);
        if (!active_) return;
        sets_[next_].pending = true;
        next_   = (next_ + 1) % kSets;
        active_ = false;
    }

    StageTiming mode = StageTiming::Queries;

    /// The newest finished measurement.
    const StepTimings& latest() const { return latest_; }
    void clear() { latest_ = StepTimings{}; }

private:
    using Clock = std::chrono::steady_clock;
    using Times = std::array<double, PartCount>;
    static constexpr std::size_t kSets = 4;
    struct Set {
        std::array<GLuint, PartCount> queries{};
        bool pending    = false;
        int  iterations = 0;
    };

    void collect() {
        for (std::size_t n = 0; n < kSets; ++n) {  // oldest first
            Set& s = sets_[(next_ + n) % kSets];
            if (!s.pending) continue;
            GLint ready = GL_FALSE;
            glGetQueryObjectiv(s.queries[PartCount - 1], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (ready != GL_TRUE) return;
            Times ms{};
            for (int p = 0; p < PartCount; ++p) {
                GLuint64 ns = 0;
                glGetQueryObjectui64v(s.queries[static_cast<std::size_t>(p)], GL_QUERY_RESULT, &ns);
                ms[static_cast<std::size_t>(p)] = static_cast<double>(ns) / 1e6;
            }
            store(ms, s.iterations);
            s.pending = false;
        }
    }

    void store(const Times& ms, int iterations) {
        latest_[Stage::Sources]        = ms[Sources];
        latest_[Stage::Forces]         = ms[Forces];
        latest_[Stage::AdvectVelocity] = ms[AdvectVelocity];
        latest_[Stage::Project]        = ms[Divergence] + ms[Pressure] + ms[Gradient];
        latest_[Stage::AdvectScalars]  = ms[AdvectScalars];
        latest_.jacobiIterationMs      = iterations > 0 ? ms[Pressure] / iterations : 0.0;
    }

    std::array<Set, kSets> sets_{};
    std::size_t            next_   = 0;
    bool                   active_ = false;
    bool                   waiting_ = false;
    int                    waitIterations_ = 0;
    Clock::time_point      last_{};
    Times                  waited_{};
    StepTimings            latest_;
};

} // namespace smoke::gpu
