#include "smokegpu/GpuSolver.h"

#include <glad/glad.h>

#include <stdexcept>

namespace smoke::gpu {

GpuSolver::GpuSolver(const GridSize& grid, const SmokeParams& params) : grid_(grid), params_(params) {
    if (!GLAD_GL_VERSION_4_3)
        throw std::runtime_error("GpuSolver needs a current OpenGL 4.3+ context (compute shaders)");
    if (!grid_.valid())
        throw std::invalid_argument("GpuSolver: invalid grid size");
    allocate();
}

GpuSolver::~GpuSolver() { release(); }

long long GpuSolver::paddedCells() const {
    return 1LL * (grid_.nx + 2) * (grid_.ny + 2) * (grid_.nz + 2);
}

void GpuSolver::allocate() {
    const auto bytes = static_cast<GLsizeiptr>(paddedCells() * static_cast<long long>(sizeof(float)));
    glGenBuffers(FieldCount, buffers_.data());
    for (unsigned id : buffers_) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, id);
        glBufferData(GL_SHADER_STORAGE_BUFFER, bytes, nullptr, GL_DYNAMIC_COPY);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    reset();
}

void GpuSolver::release() {
    if (buffers_[0] != 0) glDeleteBuffers(FieldCount, buffers_.data());
    buffers_.fill(0);
}

void GpuSolver::reset() {
    const float zero = 0.0f;
    for (unsigned id : buffers_) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, id);
        glClearBufferData(GL_SHADER_STORAGE_BUFFER, GL_R32F, GL_RED, GL_FLOAT, &zero);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    timings_ = StepTimings{};
    steps_   = 0;
}

void GpuSolver::resize(const GridSize& newSize) {
    if (!newSize.valid())
        throw std::invalid_argument("GpuSolver::resize: invalid grid size");
    release();
    grid_ = newSize;
    allocate();
}

void GpuSolver::step(float dt) {
    (void)dt;
    timings_ = StepTimings{};
    // G2 (GPU/README.md): one compute shader per stage, in the order of MATH.md section 2:
    //   Sources -> Forces -> AdvectVelocity -> Project -> AdvectScalars,
    // each timed with a GL_TIME_ELAPSED query into timings_.
    ++steps_;
}

DensityView GpuSolver::density() const {
    const long long cells = paddedCells();
    hostDensity_.resize(static_cast<std::size_t>(cells));
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);  // writes of earlier shaders are visible to the copy
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers_[Density]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(cells * static_cast<long long>(sizeof(float))),
                       hostDensity_.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Packed layout (no row padding on the GPU): strideJ = nx+2, strideK = (nx+2)(ny+2).
    DensityView view;
    view.nx      = grid_.nx;
    view.ny      = grid_.ny;
    view.nz      = grid_.nz;
    view.strideJ = grid_.nx + 2;
    view.strideK = (grid_.nx + 2) * (grid_.ny + 2);
    view.origin  = hostDensity_.data() + 1 + view.strideJ + view.strideK;  // interior cell (0,0,0)
    return view;
}

} // namespace smoke::gpu
