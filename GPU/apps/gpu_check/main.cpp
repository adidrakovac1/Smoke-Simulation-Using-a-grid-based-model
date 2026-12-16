// smoke_gpu_check (G0, GPU/README.md): can this computer run the GPU part?
//
//   1. opens an OpenGL context and prints vendor, GPU and version;
//   2. if OpenGL 4.3 (compute shaders) is missing, says so and exits with code 2
//      (macOS: OpenGL stops at 4.1; a Metal version is an open point, PROVJERITI: GPU/metal/README.md);
//   3. runs a small compute shader (check_saxpy.comp) and compares every value with the CPU result;
//   4. creates a GpuSolver on a 64^3 grid and checks that the density starts at zero after reset.
//
// Exit codes: 0 = OK, 1 = an error or a wrong result, 2 = no compute shaders on this computer.

#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"
#include "../../src/ComputeProgram.h"

#include <glad/glad.h>

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

namespace {

int checkSaxpy() {
    using smoke::gpu::ComputeProgram;
    ComputeProgram program;
    std::string error;
    if (!program.load("check_saxpy.comp", error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 1;
    }

    // Small integers: a*x+y is exact in float, so the GPU must give EXACTLY the CPU value.
    const unsigned n = 1u << 20;
    const float    a = 2.0f;
    std::vector<float> x(n), y(n), expected(n);
    for (unsigned i = 0; i < n; ++i) {
        x[i]        = static_cast<float>(i % 1024);
        y[i]        = static_cast<float>(i % 7);
        expected[i] = a * x[i] + y[i];
    }

    GLuint buffers[2] = {0, 0};
    glGenBuffers(2, buffers);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffers[0]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(n * sizeof(float)), x.data(), GL_STATIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buffers[1]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(n * sizeof(float)), y.data(), GL_DYNAMIC_COPY);

    program.use();
    glUniform1f(glGetUniformLocation(program.id(), "a"), a);
    glUniform1ui(glGetUniformLocation(program.id(), "count"), n);

    GLuint query = 0;
    glGenQueries(1, &query);
    glBeginQuery(GL_TIME_ELAPSED, query);
    ComputeProgram::dispatch1D(n, 256);
    glEndQuery(GL_TIME_ELAPSED);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);

    std::vector<float> result(n);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers[1]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(n * sizeof(float)), result.data());
    GLuint64 ns = 0;
    glGetQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
    glDeleteQueries(1, &query);
    glDeleteBuffers(2, buffers);

    unsigned wrong = 0;
    for (unsigned i = 0; i < n; ++i)
        if (result[i] != expected[i]) ++wrong;
    // One run, no warm-up: this time only shows that GPU timing works; it is NOT a measurement (OPTIMIZATION.md).
    std::printf("compute shader: %u elemenata, %u pogresnih, vrijeme GPU-a %.3f ms (jedno pokretanje, nije mjerenje)\n",
                n, wrong, static_cast<double>(ns) / 1e6);
    return wrong == 0 ? 0 : 1;
}

int checkSolver() {
    smoke::gpu::GpuSolver solver(smoke::GridSize{64, 64, 64});
    solver.step();
    const smoke::DensityView d = solver.density();
    long long nonZero = 0;
    for (int k = 0; k < d.nz; ++k)
        for (int j = 0; j < d.ny; ++j)
            for (int i = 0; i < d.nx; ++i)
                if (d.origin[i + d.strideJ * j + d.strideK * k] != 0.0f) ++nonZero;
    std::printf("GpuSolver: mreza %dx%dx%d, koraka %lld, celija razlicitih od nule %lld (ocekivano 0: faze jos nisu napisane, G2)\n",
                d.nx, d.ny, d.nz, solver.stepCount(), nonZero);
    return nonZero == 0 ? 0 : 1;
}

} // namespace

int main() {
    smoke::gpu::GpuContext context;
    std::string error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 1;
    }
    const smoke::gpu::GlInfo& gl = context.info();
    std::printf("OpenGL %d.%d | %s | %s\n  %s\n", gl.major, gl.minor, gl.vendor.c_str(), gl.renderer.c_str(),
                gl.version.c_str());

    if (!gl.compute) {
        std::printf("Ovaj racunar nema OpenGL 4.3 (compute shadere): GPU dio se ovdje ne moze pokrenuti.\n");
#if defined(__APPLE__)
        std::printf("macOS: OpenGL staje na 4.1. GPU verzija za Mac preko Metala: PROVJERITI (GPU/metal/README.md).\n");
#endif
        return 2;
    }

    try {
        const int saxpy  = checkSaxpy();
        const int solver = checkSolver();
        const bool ok = saxpy == 0 && solver == 0;
        std::printf("%s\n", ok ? "OK: GPU dio moze raditi na ovom racunaru." : "NIJE PROSLO.");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
