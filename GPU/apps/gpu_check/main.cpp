// smoke_gpu_check (G0, GPU/README.md): can this computer run the GPU part?
//
//   1. opens an OpenGL context and prints vendor, GPU and version;
//   2. for EVERY path the context supports (compute: OpenGL 4.3+, fragment: 4.1+, decision D29):
//      a) runs a small kernel (check_neighbours.glsl) and compares every cell with the CPU result;
//      b) checks that filling a field reaches every cell of every layer;
//      c) runs a GpuSolver on a 64^3 grid: density zero at the start, smoke after a step, zero after reset;
//      d) solves the pressure with multigrid (D30) and checks that the error really falls.
//
// Exit codes: 0 = OK, 1 = an error or a wrong result, 2 = no OpenGL 4.1+ context could be created.

#include "FieldTexture.h"
#include "GridKernel.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include <glad/glad.h>

#include <cstdio>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace smoke::gpu;

// Different sizes per axis, not multiples of the work group size: swapped axes or a missed edge show up.
const smoke::GridSize kGrid{21, 14, 10};

bool checkKernel(GpuPath path) {
    GridKernel  kernel;
    std::string error;
    if (!kernel.load("check_neighbours.glsl", path, CellFormat::R, error)) {
        std::printf("  GRESKA: %s\n", error.c_str());
        return false;
    }

    FieldTexture x, y, out;
    x.allocate(kGrid);
    y.allocate(kGrid);
    out.allocate(kGrid);

    // Small integers: the formula is exact in float, so the GPU must give EXACTLY the CPU value.
    const float  a = 3.0f, untouched = -7.0f;
    const int    sx = x.sizeX(), sy = x.sizeY(), sz = x.sizeZ();
    const size_t dj = static_cast<size_t>(sx), dk = dj * static_cast<size_t>(sy);
    std::vector<float> hx(static_cast<size_t>(x.cells())), hy(hx.size()), expected(hx.size(), untouched);
    for (size_t q = 0; q < hx.size(); ++q) {
        hx[q] = static_cast<float>(q * 31 % 1021);
        hy[q] = static_cast<float>(q * 17 % 251);
    }
    for (int k = 1; k < sz - 1; ++k)
        for (int j = 1; j < sy - 1; ++j)
            for (int i = 1; i < sx - 1; ++i) {
                const size_t q = static_cast<size_t>(i) + dj * static_cast<size_t>(j) + dk * static_cast<size_t>(k);
                expected[q] = a * hx[q] + hy[q - 1] + 2 * hy[q + 1] + 4 * hy[q - dj] + 8 * hy[q + dj] +
                              16 * hy[q - dk] + 32 * hy[q + dk];
            }
    x.upload(hx);
    y.upload(hy);
    out.fill(untouched);  // the ghost layer must keep this value

    GLuint query = 0;
    glGenQueries(1, &query);
    kernel.use();
    kernel.setInput("x", 0, x);
    kernel.setInput("y", 1, y);
    kernel.set("a", a);
    glBeginQuery(GL_TIME_ELAPSED, query);
    kernel.run(out, CellBox::interior(out));
    glEndQuery(GL_TIME_ELAPSED);

    std::vector<float> result;
    out.download(result);
    GLuint64 ns = 0;
    glGetQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
    glDeleteQueries(1, &query);

    size_t wrong = 0;
    for (size_t q = 0; q < result.size(); ++q)
        if (result[q] != expected[q]) ++wrong;
    // One run, no warm-up: this time only shows that GPU timing works; it is NOT a measurement (OPTIMIZATION.md).
    std::printf("  shader: %zu celija, %zu pogresnih, vrijeme GPU-a %.3f ms (jedno pokretanje, nije mjerenje)\n",
                result.size(), wrong, static_cast<double>(ns) / 1e6);
    return wrong == 0;
}

bool checkFill() {
    FieldTexture field;
    field.allocate(kGrid);
    std::vector<float> values;
    size_t wrong = 0;
    for (const float value : {5.0f, 0.0f}) {
        field.fill(value);
        field.download(values);
        for (float v : values)
            if (v != value) ++wrong;
    }
    std::printf("  brisanje polja: %zu pogresnih celija\n", wrong);
    return wrong == 0;
}

double totalDensity(const GpuSolver& solver) {
    const smoke::DensityView d = solver.density();
    double sum = 0.0;
    for (int k = 0; k < d.nz; ++k)
        for (int j = 0; j < d.ny; ++j)
            for (int i = 0; i < d.nx; ++i) sum += d.origin[i + d.strideJ * j + d.strideK * k];
    return sum;
}

bool checkSolver(GpuPath path) {
    GpuSolver    solver(smoke::GridSize{64, 64, 64}, smoke::SmokeParams{}, path);
    const double before = totalDensity(solver);
    solver.step();
    const double after = totalDensity(solver);
    solver.reset();
    const double cleared = totalDensity(solver);
    std::printf("  GpuSolver 64x64x64: ukupna gustina na pocetku %.4g, poslije koraka %.4g, poslije reseta %.4g\n",
                before, after, cleared);
    return before == 0.0 && after > 0.0 && cleared == 0.0;
}

// 8 V-cycles from p = 0. Measured on PC-1 for a box without obstacles: the error falls about 6 to 13 times per cycle
// until float precision stops it, about 1e-6 of the start. The limit leaves a wide margin.
bool checkMultigrid(GpuPath path) {
    constexpr double kLimit = 1e-4;
    smoke::SmokeParams params;
    GpuSolver solver(smoke::GridSize{40, 24, 33}, params, path);  // also an odd size
    for (int s = 0; s < 20; ++s) solver.step();
    PressureSettings multigrid;
    multigrid.method = PressureMethod::Multigrid;
    multigrid.cycles = 8;
    params.jacobiIterations = 0;
    const double start = solver.measurePressure(params, PressureSettings{}).rmsResidual;
    const double end   = solver.measurePressure(params, multigrid).rmsResidual;
    std::printf("  multigrid 40x24x33: ostatak %.3g -> %.3g poslije 8 V-ciklusa (granica %.0e pocetnog)\n", start, end,
                kLimit);
    return start > 0.0 && end < kLimit * start;
}

} // namespace

int main() {
    GpuContext  context;
    std::string error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    const GlInfo& gl = context.info();
    std::printf("OpenGL %d.%d | %s | %s\n  %s\n", gl.major, gl.minor, gl.vendor.c_str(), gl.renderer.c_str(),
                gl.version.c_str());

    try {
        bool ok = true;
        for (const GpuPath path : {GpuPath::Compute, GpuPath::Fragment}) {
            if (!pathSupported(path)) {
                std::printf("put %s: nije dostupan na ovom racunaru\n", pathName(path));
                continue;
            }
            std::printf("put %s:\n", pathName(path));
            ok = checkKernel(path) && ok;
            ok = checkFill() && ok;
            ok = checkSolver(path) && ok;
            ok = checkMultigrid(path) && ok;
            const GLenum glError = glGetError();
            if (glError != GL_NO_ERROR) {
                std::printf("  GRESKA: OpenGL greska 0x%x\n", glError);
                ok = false;
            }
        }
        if (ok) std::printf("OK: GPU dio radi na ovom racunaru, koristi se put %s.\n", pathName(bestPath()));
        else    std::printf("NIJE PROSLO.\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
