// smoke_gpu_duct (D43, GPU/README.md, section 13): do the ventilation ducts of the building carry air as they should?
//
//   smoke_gpu_duct [--celija 0.1] [--koraci 900] [--sve da|ne] [--uglovi da|ne] [--profil da|ne]
//                  [--samo protok|geometrija|dim|zaklopke|vrata|citanje]
//
// Every door and window is closed and nothing burns; the fan in the duct for the smoke moves the air. Air is incompressible,
// so what goes through one section of a duct must go through every other one, and come back through the return duct:
//   1. flow: the same in all sections between two grilles, and supply = return, as the mean of the second half of the steps.
//      --sve da repeats it for several pressure solvers: a narrow, long duct asks more of them than a room;
//   2. one duct alone (the return is closed): a sealed room cannot take in air, so almost no flow;
//   3. exhaust, the flaps to the outside open and the store closed: the same rule, what leaves the building comes in;
//      In 1 and 3 also the pressure along that duct: over the fan it must rise as the fan's curve says for this flow, and in the
//      straight part the air must lose the momentum that Darcy and Weisbach say; and the flow next to the one that a calculation by hand gives;
//   4. geometry: the cells of the ducts, no hole in the sheet metal except the open grilles;
//   5. smoke: going round it reaches the closed store, without ducts it does not; with the exhaust it leaves the building
//      and none is in the store. Both leave less in the kitchen than there is without ducts. None ever leaks into the living room that the ducts pass
//      through. Also: how much of the smoke that leaves comes back in with the fresh air.
//   6. cooling, with the exhaust: the same air carries the smoke and the heat along the duct, but only the heat is lost to the metal, so
//      heat / smoke must fall by exp(-k L / u), k from Dittus and Boelter;
//   7. dampers: while the air goes round a fusible link closes them at 72 degrees C; with the exhaust
//      they stay open although it is as hot; the temperature that is read without waiting is one that really was there;
//      and dampers that are closed from the start let no smoke through at all. (After closing, the amount behind them still goes up and
//      down by some percent, because the advection does not keep it exactly: it is only printed.)
//   8. doors open, as the window starts, with the exhaust: smoke leaves only through its own duct. The same without the fan in the duct for
//      fresh air shows what that fan is for, and the third row has a fire in the store and its grilles open.
//   9. the flow that the panel of the window shows, read without waiting, is one that really was there.
//
// Exit codes: 0 = OK, 1 = a wrong result, 2 = no OpenGL context.

#include "Building.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace smoke::scenes;
using smoke::CellType;
using smoke::gpu::GpuSolver;
using smoke::gpu::PressureMethod;

constexpr float kDt = 1.0f / 30.0f;  // the step of the building window (D39)

struct Options {
    float cell    = 0.1f;
    int   steps   = 900;
    bool  all     = false;  // every pressure solver, not only the one of the building window
    bool  corners = true;   // GpuSolver::setCornersByAxis, as in the building window; false = the rule of the CPU
    bool  profile = false;
    std::string only;       // one group of checks: protok (1-3), geometrija (4), dim (5, 6), zaklopke (7), vrata (8), citanje (9); empty = all
};

int cellAt(float metres, float origin, float h) { return static_cast<int>(std::lround((metres - origin) / h)) + 1; }  // the first cell after it

// Ground floor and upper floor sealed: every door and window closed, no gaps.
smoke::ObstacleGrid sealedBuilding(const smoke::GridSize& grid, const Ventilation& ventilation) {
    BuildingState state;
    state.windowsOpen = {false, false};
    state.ventilation = ventilation;
    smoke::ObstacleGrid o;
    buildingObstacles(state, grid, o, false);
    addBuildingDoors(std::vector<DoorState>(buildingDoors().size(), DoorState{0.0f, 0.0f, false}), false, {}, o);
    return o;
}

// The parameters of the building window, without the fans in the rooms.
smoke::SmokeParams parameters(const smoke::GridSize& grid, bool fire) {
    BuildingState state;
    state.sources = {fire, false, false};
    smoke::SmokeParams p;
    buildingParams(state, grid, p);
    p.dt = kDt;
    p.source.temperatureRate = 10.0f;  // as in the window (D37)
    p.fanCount = 0;
    return p;
}

struct Method {
    const char*    name;
    PressureMethod method;
    int            count;  // cycles or iterations
};

void choose(GpuSolver& solver, const Method& m) {
    solver.pressure().method = m.method;
    if (m.method == PressureMethod::Multigrid) solver.pressure().cycles = m.count;
    else solver.params().jacobiIterations = m.count;
}

// Air through the section between cells i and i + 1 of the duct, m^3/s. The velocity on a face is the mean of the two cells,
// as in divergence.glsl, so with zero divergence this number is the same everywhere between two openings.
double flowAt(const std::vector<float>& u, const smoke::GridSize& g, const Duct& d, int i) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    double sum = 0.0;
    for (int k = cellAt(d.lo.z, kBuildingBoxMin.z, h); k < cellAt(d.hi.z, kBuildingBoxMin.z, h); ++k)
        for (int j = cellAt(d.lo.y, kBuildingBoxMin.y, h); j < cellAt(d.hi.y, kBuildingBoxMin.y, h); ++j) {
            const std::size_t c = static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) *
                                  (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k));
            sum += 0.5 * (double(u[4 * c]) + u[4 * (c + 1)]);
        }
    return sum * h * h * h;  // cells/s -> m/s, times the face
}

// Mean pressure in section i of the duct, Pa.
double pressureAt(const std::vector<float>& p, const smoke::GridSize& g, const Duct& d, int i) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    double sum = 0.0;
    int    count = 0;
    for (int k = cellAt(d.lo.z, kBuildingBoxMin.z, h); k < cellAt(d.hi.z, kBuildingBoxMin.z, h); ++k)
        for (int j = cellAt(d.lo.y, kBuildingBoxMin.y, h); j < cellAt(d.hi.y, kBuildingBoxMin.y, h); ++j, ++count)
            sum += double(p[static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) *
                            (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k))]);
    return sum / count * double(smoke::gpu::kAirDensity) * double(h) * double(h) / double(kDt);
}

// Momentum that the air carries through section i of the duct per second and square metre, Pa: density * mean(u^2).
double momentumAt(const std::vector<float>& u, const smoke::GridSize& g, const Duct& d, int i) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    double sum = 0.0;
    int    count = 0;
    for (int k = cellAt(d.lo.z, kBuildingBoxMin.z, h); k < cellAt(d.hi.z, kBuildingBoxMin.z, h); ++k)
        for (int j = cellAt(d.lo.y, kBuildingBoxMin.y, h); j < cellAt(d.hi.y, kBuildingBoxMin.y, h); ++j, ++count) {
            const double v = double(h) * double(u[4 * (static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) *
                                                       (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k)))]);
            sum += v * v;
        }
    return sum / count * double(smoke::gpu::kAirDensity);
}

// The straight line closest to the pressure between a and b (metres along x).
struct Line {
    double slope = 0.0, atZero = 0.0;
    double at(double x) const { return atZero + slope * x; }
};
Line line(const smoke::GridSize& g, const std::vector<double>& pascal, float a, float b) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    for (int i = cellAt(a, kBuildingBoxMin.x, h); i < cellAt(b, kBuildingBoxMin.x, h); ++i) {
        const double x = double(kBuildingBoxMin.x) + (i - 0.5) * double(h), y = pascal[static_cast<std::size_t>(i)];
        n += 1.0; sx += x; sy += y; sxx += x * x; sxy += x * y;
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    return {slope, (sy - slope * sx) / n};
}

struct Flow {
    double mean = 0.0, least = 1e30, most = -1e30;
    void   add(double q, int count) {
        mean += q / count;
        least = std::min(least, q);
        most  = std::max(most, q);
    }
    double spread() const { return mean != 0.0 ? (most - least) / std::fabs(mean) : 0.0; }
};

// The flow of every section between the grille of the kitchen and the one of the store, or the open end, as the
// mean of many moments: in the rooms the air swirls, so the flow of one moment is up to some percent more or less.
struct Sections {
    int                 first = 0, last = 0;
    std::vector<double> flow;

    Sections(const smoke::GridSize& g, const Duct& d, bool outside) {
        const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
        first = cellAt(d.grilles.front().to, kBuildingBoxMin.x, h) + 1;
        last  = cellAt(outside ? d.hi.x : d.grilles.back().from, kBuildingBoxMin.x, h) - 2;
        flow.assign(static_cast<std::size_t>(last - first + 1), 0.0);
    }
    void add(const std::vector<float>& u, const smoke::GridSize& g, const Duct& d, int moments) {
        for (int i = first; i <= last; ++i) flow[static_cast<std::size_t>(i - first)] += flowAt(u, g, d, i) / moments;
    }
    // Only sections from metres a to b.
    Flow between(const smoke::GridSize& g, float a, float b) const {
        const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
        const int   from = std::max(first, cellAt(a, kBuildingBoxMin.x, h)), to = std::min(last, cellAt(b, kBuildingBoxMin.x, h));
        Flow f;
        for (int i = from; i <= to; ++i) f.add(flow[static_cast<std::size_t>(i - first)], to - from + 1);
        return f;
    }
    void print(const smoke::GridSize& g) const {
        const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
        for (int i = first; i <= last; i += 5)
            std::printf("      x = %6.2f m   Q = %7.4f m3/s\n", double(kBuildingBoxMin.x) + i * double(h), flow[static_cast<std::size_t>(i - first)]);
    }
};

struct Result {
    // quiet: at least kQuiet from the grilles and from the ends of the fan, where the force starts and stops at once and the
    // projection of a collocated grid leaves some divergence (GPU/README.md, section 13).
    Flow   supply, supplyAll, back, backAll;
    double speed = 0.0;  // m/s, mean over the section of the supply duct
    double rise = 0.0;  // Pa over the fan
    // Per metre in the straight part after it: fall of the pressure, and of  p + density * mean(u^2)  (Pa/m). The second one is the
    // friction alone: the pressure also changes because the profile of the flow evens out behind the fan.
    double fall = 0.0, lost = 0.0;
    double difference() const { return std::fabs(supply.mean + back.mean) / std::fabs(supply.mean); }
};

constexpr float kQuiet = 1.0f;

Result run(const smoke::GridSize& grid, const Ventilation& v, const Method& m, const Options& o, bool friction = true) {
    GpuSolver solver(grid, parameters(grid, false));
    solver.ducts() = buildingDuctAir(v, grid);
    if (!friction)
        for (smoke::gpu::DuctAir& d : solver.ducts()) d.diameter = 1.0e9f;  // f L / D = 0
    choose(solver, m);
    solver.setCornersByAxis(o.corners);
    solver.setObstacles(sealedBuilding(grid, v));
    constexpr int kEvery = 5;
    const int     moments = std::max(1, o.steps / 2 / kEvery);
    const Duct &  d = buildingDucts()[0], &e = buildingDucts()[1];
    Sections      supply(grid, d, v.outside), back(grid, e, v.outside);
    std::vector<float>  u, p;
    std::vector<double> pascal(static_cast<std::size_t>(grid.nx + 2), 0.0), momentum = pascal;
    for (int s = 1; s <= o.steps; ++s) {
        solver.step(kDt);
        if ((o.steps - s) % kEvery != 0 || (o.steps - s) / kEvery >= moments) continue;
        solver.downloadVelocity(u);
        supply.add(u, grid, d, moments);
        back.add(u, grid, e, moments);
        solver.downloadPressure(p);
        for (int i = 1; i <= grid.nx; ++i) {
            pascal[static_cast<std::size_t>(i)] += pressureAt(p, grid, d, i) / moments;
            momentum[static_cast<std::size_t>(i)] += momentumAt(u, grid, d, i) / moments;
        }
    }
    if (o.profile) {
        std::printf("    %s, odvod:\n", m.name);
        supply.print(grid);
        for (float x = -7.9f; x < d.hi.x; x += 0.5f)
            std::printf("      x = %6.2f m   p = %8.3f Pa   srednje u^2 / (srednje u)^2 = %.3f\n", double(x), pascal[static_cast<std::size_t>(cellAt(x, kBuildingBoxMin.x, kBuildingBoxSize.x / float(grid.nx)))],
                        momentum[static_cast<std::size_t>(cellAt(x, kBuildingBoxMin.x, kBuildingBoxSize.x / float(grid.nx)))] / double(smoke::gpu::kAirDensity) /
                            std::pow(supply.between(grid, -100.0f, 100.0f).mean / double((d.hi.y - d.lo.y) * (d.hi.z - d.lo.z)), 2.0));
        std::printf("    %s, svjez zrak:\n", m.name);
        back.print(grid);
    }
    Result r;
    r.supply    = supply.between(grid, kDuctFanTo + kQuiet, (v.outside ? d.hi.x : d.grilles.back().from) - kQuiet);
    r.supplyAll = supply.between(grid, -100.0f, 100.0f);
    r.back      = back.between(grid, (v.outside ? kFreshFanTo : e.grilles.front().to) + kQuiet, (v.outside ? e.hi.x : e.grilles.back().from) - kQuiet);
    r.backAll   = back.between(grid, -100.0f, 100.0f);
    r.speed     = r.supply.mean / double((d.hi.y - d.lo.y) * (d.hi.z - d.lo.z));
    const float end = (v.outside ? d.hi.x : d.grilles.back().from) - kQuiet;
    const Line after = line(grid, pascal, kDuctFanTo + kQuiet, end), before = line(grid, pascal, d.lo.x + 2.0f, kDuctFanFrom - kQuiet);
    const double middle = 0.5 * double(kDuctFanFrom + kDuctFanTo);  // both lines carried on to here: the friction inside the fan drops out
    r.rise     = after.at(middle) - before.at(middle);
    r.fall     = -after.slope;
    r.lost     = r.fall - line(grid, momentum, kDuctFanTo + kQuiet, end).slope;
    return r;
}

// The formulas of shaders/ducts.glsl once more, in double: what the numbers of the simulation are compared with.
double fanPressure(double flow) { return double(kDuctFanPressure) * (1.0 - flow * flow / double(kDuctFanFlow * kDuctFanFlow)); }
double frictionPerMetre(double speed, double diameter) {
    const double re = speed * diameter / double(smoke::gpu::kAirViscosity), r = double(kDuctRoughness) / diameter / 3.7;
    const double root = -2.0 * std::log10(r - 4.518 / re * std::log10(6.9 / re + std::pow(r, 1.11)));
    return 0.5 * double(smoke::gpu::kAirDensity) * speed * speed / (root * root * diameter);
}

// By hand: the flow at which the fan (with the exhaust: both fans) gives just what both ducts take: friction, and at each duct an entry with a sharp edge
// (K = 0.5) and an exit (K = 1.0), ASHRAE fittings 1-1 and 2-1. The turns at the grilles and the rooms are left out.
double flowByHand(const Ventilation& v) {
    double low = 0.01, high = double(kDuctFanFlow);
    for (int n = 0; n < 60; ++n) {
        const double q = 0.5 * (low + high);
        double needed = 0.0;
        for (const Duct& d : buildingDucts()) {
            const double height = double(d.hi.y - d.lo.y), width = double(d.hi.z - d.lo.z), speed = q / (height * width);
            const double from = 0.5 * double(d.grilles[0].from + d.grilles[0].to);
            const double to   = v.outside ? double(d.hi.x) : 0.5 * double(d.grilles[2].from + d.grilles[2].to);
            needed += (to - from) * frictionPerMetre(speed, 2.0 * height * width / (height + width)) + 1.5 * 0.5 * double(smoke::gpu::kAirDensity) * speed * speed;
        }
        (needed < (v.outside ? 2.0 : 1.0) * fanPressure(q) ? low : high) = q;
    }
    return low;
}

bool checkPressure(const Result& r, const Ventilation& v) {
    const Duct&  d = buildingDucts()[0];
    const double diameter = 2.0 * double(d.hi.y - d.lo.y) * double(d.hi.z - d.lo.z) / double(d.hi.y - d.lo.y + d.hi.z - d.lo.z);
    const double curve = fanPressure(r.supply.mean), friction = frictionPerMetre(r.speed, diameter), byHand = flowByHand(v);
    const bool ok = std::fabs(r.rise - curve) < 0.05 * curve;
    std::printf("   ventilator: %.1f Pa, po krivoj %.1f Pa  %s\n   ravni dio: impuls opada %.3f Pa/m, trenje po formuli %.3f Pa/m (sam pritisak %.3f)\n", r.rise, curve,
                ok ? "OK" : "NIJE PROSLO", r.lost, friction, r.fall);
    std::printf("   protok %.4f m3/s, rucni racun %.4f m3/s (samo poredjenje)\n", r.supply.mean, byHand);
    return ok;
}

bool checkFlow(const smoke::GridSize& grid, const Options& o) {
    Ventilation both;
    both.on = true;
    std::printf("1. protok, sve zatvoreno, %d koraka, prosjek druge polovine; raspon duz mirnog dijela (duz cijelog kanala)\n", o.steps);
    std::printf("   %-22s %8s %8s %9s   %-17s %-17s %s\n", "pritisak", "odvod", "svjez", "razlika", "raspon odvoda", "raspon svjezeg", "brzina");
    const Method methods[] = {{"kao u prozoru", PressureMethod::Multigrid, buildingCycles(grid)},
                              {"multigrid, 1 ciklus", PressureMethod::Multigrid, 1},
                              {"multigrid, 2 ciklusa", PressureMethod::Multigrid, 2},
                              {"multigrid, 4 ciklusa", PressureMethod::Multigrid, 4},
                              {"multigrid, 8 ciklusa", PressureMethod::Multigrid, 8},
                              {"SOR, 6 iteracija", PressureMethod::FromParams, 6},
                              {"SOR, 40 iteracija", PressureMethod::FromParams, 40}};
    Result window;  // the first one: the solver of the building window
    for (const Method& m : methods) {
        const Result r = run(grid, both, m, o);
        std::printf("   %-22s %8.4f %8.4f %7.2f %%   %5.2f %% (%5.2f %%) %5.2f %% (%5.2f %%) %5.2f m/s\n", m.name, r.supply.mean, r.back.mean,
                    100.0 * r.difference(), 100.0 * r.supply.spread(), 100.0 * r.supplyAll.spread(), 100.0 * r.back.spread(),
                    100.0 * r.backAll.spread(), r.speed);
        if (&m == methods) window = r;
        if (!o.all) break;
    }
    constexpr double kLimit = 0.05;
    const auto good = [](const Result& r) {
        return r.supply.mean > 0.0 && r.supply.spread() < kLimit && r.back.spread() < kLimit && r.difference() < kLimit;
    };
    const bool ok = good(window);
    std::printf("   prvi red: %s (granica %.0f %% za razliku i mirni dio)\n", ok ? "OK" : "NIJE PROSLO", 100.0 * kLimit);
    const bool pressure = checkPressure(window, both);
    Ventilation one = both;
    one.open[1] = {false, false, false};
    const Result r = run(grid, one, methods[0], o);
    const bool small = std::fabs(r.supply.mean) < 0.05 * window.supply.mean;
    std::printf("2. kruzenje, drugi kanal zatvoren: odvod %.4f m3/s, %.1f %% od %.4f  %s\n", r.supply.mean, 100.0 * r.supply.mean / window.supply.mean,
                window.supply.mean, small ? "OK" : "NIJE PROSLO");
    Ventilation exhaust = both;
    exhaust.setExhaust(true);
    const Result out = run(grid, exhaust, methods[0], o);
    std::printf("3. odvod napolje: izlazi %.4f, ulazi %.4f m3/s, razlika %.2f %%, raspon %.2f %% i %.2f %%  %s\n", out.supply.mean, -out.back.mean,
                100.0 * out.difference(), 100.0 * out.supply.spread(), 100.0 * out.back.spread(), good(out) ? "OK" : "NIJE PROSLO");
    const bool pressureOut = checkPressure(out, exhaust);
    // What the grid itself takes from the air is in both runs, so the difference is the friction of the formula.
    const Result smooth   = run(grid, exhaust, methods[0], o, false);
    const double diameter = double(buildingDucts()[0].hi.y - buildingDucts()[0].lo.y);  // a square
    const double measured = out.lost - smooth.lost, expected = frictionPerMetre(out.speed, diameter);
    const bool   friction = std::fabs(measured - expected) < 0.1 * expected && out.supply.mean < smooth.supply.mean;
    std::printf("   isti kanal bez trenja: %.4f m3/s, impuls opada %.3f Pa/m; razlika = trenje %.3f Pa/m, po formuli %.3f Pa/m  %s\n", smooth.supply.mean, smooth.lost,
                measured, expected, friction ? "OK (granica 10 %)" : "NIJE PROSLO");
    return pressureOut && friction && ok && pressure && small && good(out);
}

// Walks through the air from inside each duct: with closed grilles it must stay inside, with open ones it must come out
// only in the rooms of those grilles.
bool checkGeometry(const smoke::GridSize& g) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    const auto reached = [&](const smoke::ObstacleGrid& o, const Duct& from) {
        std::vector<char>      seen(static_cast<std::size_t>(g.nx + 2) * static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(g.nz + 2), 0);
        std::vector<std::array<int, 3>> todo;
        const auto visit = [&](int i, int j, int k) {
            if (i < 1 || j < 1 || k < 1 || i > g.nx || j > g.ny || k > g.nz || o.at(i, j, k) == CellType::Solid) return;
            char& s = seen[static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k))];
            if (s) return;
            s = 1;
            todo.push_back({i, j, k});
        };
        visit(cellAt(from.lo.x, kBuildingBoxMin.x, h), cellAt(from.lo.y, kBuildingBoxMin.y, h), cellAt(from.lo.z, kBuildingBoxMin.z, h));
        std::size_t count = 0;
        while (!todo.empty()) {
            const auto [i, j, k] = todo.back();
            todo.pop_back();
            ++count;
            visit(i - 1, j, k); visit(i + 1, j, k); visit(i, j - 1, k); visit(i, j + 1, k); visit(i, j, k - 1); visit(i, j, k + 1);
        }
        const auto at = [&](float x, float y, float z) {
            return seen[static_cast<std::size_t>(cellAt(x, kBuildingBoxMin.x, h)) + static_cast<std::size_t>(g.nx + 2) *
                        (static_cast<std::size_t>(cellAt(y, kBuildingBoxMin.y, h)) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(cellAt(z, kBuildingBoxMin.z, h)))] != 0;
        };
        // One point in each room, one in the corridor, one outside.
        return std::pair{count, std::array<bool, 5>{at(-6.0f, 1.0f, -4.0f), at(0.0f, 1.0f, -4.0f), at(6.0f, 1.0f, -4.0f), at(0.0f, 1.0f, 0.0f), at(11.6f, 1.0f, -4.0f)}};
    };
    bool ok = true;
    for (std::size_t n = 0; n < 2; ++n) {
        const Duct& d = buildingDucts()[n];
        Ventilation v;
        v.on   = true;
        v.open = {};
        const auto expected = static_cast<std::size_t>(std::lround((d.flap - d.lo.x) / h) * std::lround((d.hi.y - d.lo.y) / h) * std::lround((d.hi.z - d.lo.z) / h));
        ok = reached(sealedBuilding(g, v), d).first == expected && ok;
        for (std::size_t r = 0; r < 3; ++r) {
            v.open          = {};
            v.open[n][r]    = true;
            const auto rooms = reached(sealedBuilding(g, v), d).second;
            for (std::size_t s = 0; s < 5; ++s) ok = rooms[s] == (s == r) && ok;
        }
        v.open    = {};
        v.outside = true;
        const auto rooms = reached(sealedBuilding(g, v), d).second;
        for (std::size_t s = 0; s < 5; ++s) ok = rooms[s] == (s == 4) && ok;
        // A closed damper: from the side of the kitchen only the kitchen.
        v.open   = {std::array<bool, 3>{true, true, true}, std::array<bool, 3>{true, true, true}};
        v.damper = Damper::Closed;
        const auto shut = reached(sealedBuilding(g, v), d).second;
        for (std::size_t s = 0; s < 5; ++s) ok = shut[s] == (s == 0) && ok;
    }
    std::printf("4. geometrija: zatvoren kanal ne propusta, svaka resetka vodi samo u svoju sobu, klapna samo napolje, zaklopka zatvara  %s\n", ok ? "OK" : "NIJE PROSLO");
    return ok;
}

// Sum of the density in the kitchen, the living room, the store and outside, without the ducts themselves.
std::array<double, 4> smokeInRooms(const GpuSolver& solver) {
    const smoke::DensityView v = solver.density();
    const float h = kBuildingBoxSize.x / static_cast<float>(v.nx);
    std::array<double, 4> sum{};
    for (int k = 0; k < v.nz; ++k)
        for (int j = 0; j < v.ny; ++j)
            for (int i = 0; i < v.nx; ++i) {
                const Vec3 p{kBuildingBoxMin.x + (float(i) + 0.5f) * h, (float(j) + 0.5f) * h, kBuildingBoxMin.z + (float(k) + 0.5f) * h};
                const double density = v.origin[i + v.strideJ * j + v.strideK * k];
                if (std::fabs(p.x) > 11.0f || std::fabs(p.z) > 8.6f) {
                    sum[3] += density;
                    continue;
                }
                if (p.y > 3.0f || p.z < -8.4f || p.z > -1.4f || std::fabs(p.x) > 10.8f) continue;
                bool inside = false;
                for (const Duct& d : buildingDucts())
                    inside = inside || (p.x > d.lo.x && p.x < d.hi.x && p.y > d.lo.y - kDuctWall && p.z > d.lo.z && p.z < d.hi.z);
                if (inside) continue;
                sum[p.x < -3.6f ? 0 : p.x < 3.6f ? 1 : 2] += density;
            }
    return sum;
}

// Smoke carried through the section of the duct at x metres, per second (sum of the density as above, so the same unit).
// outwards: only where the air goes towards +x, so that smoke leaving along the ceiling is not hidden by clean air below it.
double smokeThrough(const GpuSolver& solver, const std::vector<float>& u, const Duct& d, float x, bool outwards = false) {
    const smoke::DensityView v = solver.density();
    const float h = kBuildingBoxSize.x / static_cast<float>(v.nx);
    const int   i = cellAt(x, kBuildingBoxMin.x, h);
    double sum = 0.0;
    for (int k = cellAt(d.lo.z, kBuildingBoxMin.z, h); k < cellAt(d.hi.z, kBuildingBoxMin.z, h); ++k)
        for (int j = cellAt(d.lo.y, kBuildingBoxMin.y, h); j < cellAt(d.hi.y, kBuildingBoxMin.y, h); ++j) {
            const std::size_t c = static_cast<std::size_t>(i) + static_cast<std::size_t>(v.nx + 2) *
                                  (static_cast<std::size_t>(j) + static_cast<std::size_t>(v.ny + 2) * static_cast<std::size_t>(k));
            if (outwards && u[4 * c] < 0.0f) continue;
            sum += double(u[4 * c]) * v.origin[(i - 1) + v.strideJ * (j - 1) + v.strideK * (k - 1)];
        }
    return sum;
}

// The same for the heat: temperature above the ambient one, which is 0 here.
double heatThrough(const std::vector<float>& temperature, const std::vector<float>& u, const smoke::GridSize& g, const Duct& d, float x) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    const int   i = cellAt(x, kBuildingBoxMin.x, h);
    double sum = 0.0;
    for (int k = cellAt(d.lo.z, kBuildingBoxMin.z, h); k < cellAt(d.hi.z, kBuildingBoxMin.z, h); ++k)
        for (int j = cellAt(d.lo.y, kBuildingBoxMin.y, h); j < cellAt(d.hi.y, kBuildingBoxMin.y, h); ++j) {
            const std::size_t c = static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) *
                                  (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k));
            sum += double(u[4 * c]) * double(temperature[c]);
        }
    return sum;
}

// k of shaders/duct_cooling.glsl once more, in double, 1/s; speed in m/s.
double coolingRate(double speed, double diameter) {
    using namespace smoke::gpu;
    const double nusselt = 0.023 * std::pow(speed * diameter / double(kAirViscosity), 0.8) * std::pow(double(kAirPrandtl), 0.3);
    return 4.0 * nusselt * double(kAirConductivity) / (double(kAirDensity) * double(kAirHeat) * diameter * diameter);
}

// Smoke beyond the dampers: everything east of the kitchen.
double smokeBeyondDampers(const GpuSolver& solver) {
    const smoke::DensityView v = solver.density();
    const int first = cellAt(kDamperTo, kBuildingBoxMin.x, kBuildingBoxSize.x / static_cast<float>(v.nx)) - 1;
    double sum = 0.0;
    for (int k = 0; k < v.nz; ++k)
        for (int j = 0; j < v.ny; ++j)
            for (int i = first; i < v.nx; ++i) sum += double(v.origin[i + v.strideJ * j + v.strideK * k]);
    return sum;
}

bool checkDampers(const smoke::GridSize& grid, const Options& o) {
    std::printf("7. zaklopke, prag %.0f C, vatra u kuhinji s dvostrukom toplotom\n", double(kFuseCelsius));
    bool ok = true;
    for (const bool exhaust : {false, true}) {
        Ventilation v;
        v.on = true;
        v.setExhaust(exhaust);
        // Twice the heat of the window: with that one the fusible link stays near its limit, and whether it melts is up to the swirls.
        smoke::SmokeParams p = parameters(grid, true);
        p.source.temperatureRate *= 2.0f;
        GpuSolver solver(grid, p);
        choose(solver, {"", PressureMethod::Multigrid, buildingCycles(grid)});
        solver.setCornersByAxis(o.corners);
        solver.setObstacles(sealedBuilding(grid, v));
        const auto         fuses = buildingFuses(v, grid);
        std::vector<float> values, temperature, celsius;
        std::vector<std::vector<float>> real;  // what the probes should read, every step
        int    closedAt = 0, readings = 0;
        bool   honest = true;
        double hottest = 0.0, atClosing = 0.0, smokeAtClosing = 0.0;
        for (int s = 1; s <= (closedAt ? closedAt + o.steps / 2 : o.steps); ++s) {
            solver.ducts() = buildingDuctAir(v, grid);
            solver.setProbes(fuses);
            solver.step(kDt);
            if (closedAt) continue;
            solver.downloadTemperature(temperature);
            real.emplace_back();
            for (const auto& [i, j, k] : fuses)
                real.back().push_back(temperature[static_cast<std::size_t>(i) + static_cast<std::size_t>(grid.nx + 2) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(grid.ny + 2) * static_cast<std::size_t>(k))]);
            if (solver.probeTemperatures().empty() || solver.probeTemperatures() == values) continue;
            values = solver.probeTemperatures();
            ++readings;
            honest = honest && std::find(real.begin(), real.end(), values) != real.end();
            celsius.clear();
            for (float t : values) celsius.push_back(buildingCelsius(t, solver.params(), grid));
            hottest = std::max(hottest, double(*std::max_element(celsius.begin(), celsius.end())));
            if (!updateBuildingDampers(v, celsius)) continue;
            closedAt       = s;
            atClosing      = hottest;
            smokeAtClosing = smokeBeyondDampers(solver);
            solver.setObstacles(sealedBuilding(grid, v));
        }
        bool good = honest && readings > 0 && (hottest >= double(kFuseCelsius) || !exhaust);
        if (exhaust) {
            good = good && closedAt == 0;
            std::printf("   odvod napolje: osigurac dosao do %.0f C, zaklopke %s", hottest, closedAt ? "ZATVORENE" : "ostale otvorene");
        } else if (closedAt == 0) {
            good = false;
            std::printf("   kruzenje: zaklopke se nisu zatvorile, najvise %.0f C", hottest);
        } else {
            const double later = smokeBeyondDampers(solver);
            std::printf("   kruzenje: zatvorene u %.1f s na %.0f C; dim iza zaklopki tada %.1f, poslije jos %.0f s %.1f", closedAt * double(kDt), atClosing,
                        smokeAtClosing, o.steps / 2 * double(kDt), later);
        }
        std::printf("; %d citanja, %s  %s\n", readings, honest ? "sva tacna" : "NEKA POGRESNA", good ? "OK" : "NIJE PROSLO");
        ok = ok && good;
    }
    Ventilation shut;
    shut.on     = true;
    shut.damper = Damper::Closed;
    GpuSolver solver(grid, parameters(grid, true));
    choose(solver, {"", PressureMethod::Multigrid, buildingCycles(grid)});
    solver.setCornersByAxis(o.corners);
    solver.setObstacles(sealedBuilding(grid, shut));
    solver.ducts() = buildingDuctAir(shut, grid);
    for (int s = 1; s <= o.steps; ++s) solver.step(kDt);
    const double kitchen = smokeInRooms(solver)[0], beyond = smokeBeyondDampers(solver);
    const bool   tight = kitchen > 0.0 && beyond <= 1e-9 * kitchen;
    std::printf("   zatvorene od pocetka, %.0f s: dim u kuhinji %.1f, iza zaklopki %.3g  %s\n", o.steps * double(kDt), kitchen, beyond, tight ? "OK" : "NIJE PROSLO");
    return ok && tight;
}

bool checkSmoke(const smoke::GridSize& grid, const Options& o) {
    std::printf("5. dim iz kuhinje, sva vrata i prozori zatvoreni, %d koraka\n   %-16s %10s %10s %10s %10s %14s\n", o.steps, "", "kuhinja", "dnevna",
                "ostava", "vani", "izaslo ukupno");
    std::array<std::array<double, 4>, 3> rooms{};
    std::array<double, 2>                passed{};  // with the exhaust: out through one duct, back in through the other
    constexpr float kCoolFrom = -7.0f, kCoolTo = 10.0f;  // metres along x
    std::array<double, 2> smokeAt{}, heatAt{};
    double                speed = 0.0;
    const char* const names[] = {"bez kanala", "kruzenje", "odvod napolje"};
    for (std::size_t n = 0; n < 3; ++n) {
        Ventilation v;
        v.on = n > 0;
        v.setExhaust(n == 2);
        GpuSolver solver(grid, parameters(grid, true));
        solver.ducts() = buildingDuctAir(v, grid);
        choose(solver, {"", PressureMethod::Multigrid, buildingCycles(grid)});
        solver.setCornersByAxis(o.corners);
        solver.setObstacles(sealedBuilding(grid, v));
        constexpr int kEvery = 5;
        std::vector<float> u, temperature;
        for (int s = 1; s <= o.steps; ++s) {
            solver.step(kDt);
            if (n != 2 || s % kEvery != 0) continue;
            solver.downloadVelocity(u);
            for (std::size_t d = 0; d < 2; ++d) passed[d] += smokeThrough(solver, u, buildingDucts()[d], 10.0f) * double(kDt) * kEvery;
            if (s <= o.steps / 2) continue;
            const Duct& d = buildingDucts()[0];
            solver.downloadTemperature(temperature);
            for (std::size_t e = 0; e < 2; ++e) {
                smokeAt[e] += smokeThrough(solver, u, d, e == 0 ? kCoolFrom : kCoolTo);
                heatAt[e] += heatThrough(temperature, u, grid, d, e == 0 ? kCoolFrom : kCoolTo);
            }
            speed += flowAt(u, grid, d, cellAt(kCoolTo, kBuildingBoxMin.x, kBuildingBoxSize.x / static_cast<float>(grid.nx))) /
                     double((d.hi.y - d.lo.y) * (d.hi.z - d.lo.z)) / ((o.steps - o.steps / 2) / kEvery);
        }
        rooms[n] = smokeInRooms(solver);
        std::printf("   %-16s %10.1f %10.2g %10.4g %10.4g", names[n], rooms[n][0], rooms[n][1], rooms[n][2], rooms[n][3]);
        if (n == 2) std::printf(" %14.1f", passed[0]);
        std::printf("\n");
    }
    std::printf("   od dima koji je izasao vratilo se sa svjezim zrakom %.2f %%\n", passed[0] > 0.0 ? 100.0 * std::fabs(passed[1]) / passed[0] : 0.0);
    const auto& [none, round, out] = rooms;
    const double nothing = 1e-9 * none[0];  // the noise of rounding is some 1e-19
    const bool ok = round[2] > nothing && none[2] <= nothing && round[1] <= nothing && out[1] <= nothing && out[2] <= nothing && out[3] > nothing &&
                    round[3] <= nothing && passed[0] > 0.0 && round[0] < none[0] && out[0] < none[0];  // the kitchen gives the same air away in both modes
    std::printf("   %s\n", ok ? "OK" : "NIJE PROSLO");
    const double rate = coolingRate(speed, double(buildingDucts()[0].hi.y - buildingDucts()[0].lo.y)), length = double(kCoolTo - kCoolFrom);
    const double kept = heatAt[1] / heatAt[0] / (smokeAt[1] / smokeAt[0]), expected = std::exp(-rate * length / speed);
    const bool   cooled = std::fabs(kept - expected) < 0.1 * (1.0 - expected);
    std::printf("6. hladjenje na %.0f m odvoda, %.2f m/s: izgubljeno %.1f %% toplote, po formuli %.1f %% (k = %.4f 1/s)  %s\n", length, speed, 100.0 * (1.0 - kept),
                100.0 * (1.0 - expected), rate, cooled ? "OK (granica 10 % gubitka)" : "NIJE PROSLO");
    return ok && cooled;
}

// Smoke that leaves the building through each duct when the doors and the windows are as at the start of the window.
bool checkOpenDoors(const smoke::GridSize& grid, const Options& o) {
    std::printf("8. odvod napolje, vrata otvorena kao na pocetku u prozoru, %d koraka\n   %-34s %14s %14s %16s\n", o.steps, "", "izaslo odvodom", "izaslo svjezim",
                "protok svjezeg");
    bool ok = true;
    // The last one: the grilles of the store open too, and a fire there (asked for in PR #22).
    for (const int variant : {0, 1, 2}) {
        const bool    freshFan = variant > 0, store = variant == 2;
        BuildingState state;
        state.ventilation.on = true;
        state.ventilation.setExhaust(true);
        state.ventilation.open[0][2] = state.ventilation.open[1][2] = store;
        smoke::ObstacleGrid obstacles;
        buildingObstacles(state, grid, obstacles, false);
        smoke::SmokeParams p = parameters(grid, true);
        if (store) {
            p.extraSources[0].radius          = buildingSources()[1].radius / kBuildingBoxSize.x;
            p.extraSources[0].temperatureRate = 10.0f;
        }
        GpuSolver solver(grid, p);
        solver.ducts() = buildingDuctAir(state.ventilation, grid);
        if (!freshFan) solver.ducts()[1].fanLast = solver.ducts()[1].fanFirst - 1;
        choose(solver, {"", PressureMethod::Multigrid, buildingCycles(grid)});
        solver.setCornersByAxis(o.corners);
        solver.setObstacles(obstacles);
        constexpr int kEvery = 5;
        std::array<double, 2> left{};
        double                flow = 0.0;
        std::vector<float>    u;
        for (int s = kEvery; s <= o.steps; s += kEvery) {
            for (int n = 0; n < kEvery; ++n) solver.step(kDt);
            solver.downloadVelocity(u);
            for (std::size_t d = 0; d < 2; ++d) left[d] += smokeThrough(solver, u, buildingDucts()[d], 10.0f, true) * double(kDt) * kEvery;
            flow += flowAt(u, grid, buildingDucts()[1], cellAt(8.0f, kBuildingBoxMin.x, kBuildingBoxSize.x / static_cast<float>(grid.nx))) / (o.steps / kEvery);
        }
        const bool good = left[0] > 0.0 && left[1] < 0.01 * left[0] && flow < 0.0;
        std::printf("   %-34s %14.1f %14.1f %11.3f m3/s  %s\n", store ? "isto, gori i ostava, resetke otv." : freshFan ? "s ventilatorom u svjezem zraku" : "bez njega", left[0], left[1], flow,
                    !freshFan ? "(samo poredjenje)" : good ? "OK (granica 1 %)" : "NIJE PROSLO");
        if (freshFan) ok = good && ok;
    }
    return ok;
}

// What the panel of the window shows (GpuSolver::ductFlows) must be the flow of one of the steps before.
bool checkReadings(const smoke::GridSize& grid, const Options& o) {
    Ventilation v;
    v.on = true;
    v.setExhaust(true);
    GpuSolver solver(grid, parameters(grid, false));
    solver.ducts() = buildingDuctAir(v, grid);
    choose(solver, {"", PressureMethod::Multigrid, buildingCycles(grid)});
    solver.setCornersByAxis(o.corners);
    solver.setObstacles(sealedBuilding(grid, v));
    std::vector<std::array<double, 2>> real;
    std::vector<float>                 u, shown;
    int  readings = 0;
    bool honest   = true;
    for (int s = 0; s < 90; ++s) {
        solver.step(kDt);
        solver.downloadVelocity(u);
        real.push_back({flowAt(u, grid, buildingDucts()[0], solver.ducts()[0].flowAt), flowAt(u, grid, buildingDucts()[1], solver.ducts()[1].flowAt)});
        if (solver.ductFlows().empty() || solver.ductFlows() == shown) continue;
        shown = solver.ductFlows();
        ++readings;
        honest = honest && shown.size() == 2 && std::any_of(real.begin(), real.end(), [&](const auto& r) {
            return std::fabs(r[0] - double(shown[0])) < 1e-4 && std::fabs(r[1] - double(shown[1])) < 1e-4; });
    }
    const bool ok = honest && readings > 0;
    std::printf("9. protok za panel: %d citanja, zadnje %.3f i %.3f m3/s, %s  %s\n", readings, shown.empty() ? 0.0 : double(shown[0]), shown.size() < 2 ? 0.0 : double(shown[1]),
                honest ? "sva tacna" : "NEKO POGRESNO", ok ? "OK" : "NIJE PROSLO");
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    Options o;
    for (int a = 1; a < argc; a += 2) {
        const std::string name = argv[a], value = a + 1 < argc ? argv[a + 1] : "";
        bool known = true;
        if (name == "--celija") known = (o.cell = static_cast<float>(std::atof(value.c_str()))) >= 0.05f && o.cell <= 0.1f;
        else if (name == "--koraci") known = (o.steps = std::atoi(value.c_str())) > 0;
        else if (name == "--sve" && (value == "da" || value == "ne")) o.all = value == "da";
        else if (name == "--uglovi" && (value == "da" || value == "ne")) o.corners = value == "da";
        else if (name == "--profil" && (value == "da" || value == "ne")) o.profile = value == "da";
        else if (name == "--samo" && (value == "protok" || value == "geometrija" || value == "dim" || value == "zaklopke" || value == "vrata" || value == "citanje")) o.only = value;
        else known = false;
        if (!known) {
            std::printf("Nepoznata opcija ili vrijednost: %s %s\nsmoke_gpu_duct [--celija 0.1] [--koraci 900] [--sve da|ne] [--uglovi da|ne] [--profil da|ne] [--samo protok|geometrija|dim|zaklopke|vrata|citanje]\n", name.c_str(), value.c_str());
            return 1;
        }
    }
    smoke::gpu::GpuContext context;
    std::string error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    try {
        const smoke::GridSize grid = buildingGrid(o.cell);
        std::printf("kanal u zgradi | %dx%dx%d | put %s\n", grid.nx, grid.ny, grid.nz, pathName(smoke::gpu::bestPath()));
        const auto wanted = [&](const char* name) { return o.only.empty() || o.only == name; };
        bool ok = true;
        if (wanted("protok")) ok = checkFlow(grid, o) && ok;
        if (wanted("geometrija")) ok = checkGeometry(grid) && ok;
        if (wanted("dim")) ok = checkSmoke(grid, o) && ok;
        if (wanted("zaklopke")) ok = checkDampers(grid, o) && ok;
        if (wanted("vrata")) ok = checkOpenDoors(grid, o) && ok;
        if (wanted("citanje")) ok = checkReadings(grid, o) && ok;
        std::printf(ok ? "OK\n" : "NIJE PROSLO.\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
