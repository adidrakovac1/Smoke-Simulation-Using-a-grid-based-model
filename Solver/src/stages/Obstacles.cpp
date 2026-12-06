#include "stages/ObstacleLists.h"
#include "stages/Stages.h"

#include <cstddef>

namespace smoke {

ObstacleLists buildObstacleLists(const ObstacleGrid& grid, const Field3D& layout) {
    ObstacleLists  lists;
    const GridSize g = grid.size();
    lists.outflowRate         = grid.outflowRate;
    for (int c = 0; c < 3; ++c) lists.bodyVelocity[c] = grid.bodyVelocity[c];
    lists.porousDrag          = grid.porousDrag;
    lists.porousDensityFilter = grid.porousDensityFilter;
    lists.isSolid.assign(layout.totalFloats(), 0);
    lists.neighbourStart.push_back(0);

    auto isSolid = [&](int i, int j, int k) { return grid.at(i, j, k) == CellType::Solid; };
    for (int k = 1; k <= g.nz; ++k)
        for (int j = 1; j <= g.ny; ++j)
            for (int i = 1; i <= g.nx; ++i) {
                const CellType type = grid.at(i, j, k);
                if (type == CellType::Fluid) continue;
                const std::uint32_t cell = static_cast<std::uint32_t>(layout.index(i, j, k));
                if (type == CellType::Outflow) {
                    lists.outflow.push_back(cell);  // applyOutflow refreshes the ghost layer itself
                    continue;
                }
                if (i == 1 || j == 1 || k == 1 || i == g.nx || j == g.ny || k == g.nz) lists.touchesWall = true;
                if (type == CellType::Porous) {
                    lists.porous.push_back(cell);
                    continue;
                }
                lists.solid.push_back(cell);
                lists.isSolid[cell] = 1;
                const bool moving = grid.isMoving(i, j, k);
                if (moving) lists.movingSolid.push_back(cell);

                // The six face neighbours that are inside the box and not solid.
                const int offsets[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
                std::uint32_t found = 0;
                for (const auto& o : offsets) {
                    const int ni = i + o[0], nj = j + o[1], nk = k + o[2];
                    if (ni < 1 || nj < 1 || nk < 1 || ni > g.nx || nj > g.ny || nk > g.nz) continue;
                    if (isSolid(ni, nj, nk)) continue;
                    lists.neighbour.push_back(static_cast<std::uint32_t>(layout.index(ni, nj, nk)));
                    lists.neighbourAxis.push_back(static_cast<std::uint8_t>(o[0] != 0 ? 0 : (o[1] != 0 ? 1 : 2)));
                    ++found;
                }
                if (found > 0) {
                    lists.boundarySolid.push_back(cell);
                    if (grid.hasMoving()) lists.boundaryMoving.push_back(moving ? 1 : 0);
                    lists.neighbourStart.push_back(static_cast<std::uint32_t>(lists.neighbour.size()));
                    lists.neighbourWeight.push_back(1.0f / static_cast<float>(found));
                }
            }
    return lists;
}

} // namespace smoke

namespace smoke::serial {

// A wall of the box is handled by the ghost layer: the ghost cell copies its interior neighbour, so the
// difference across the wall is zero (setBoundary, Scalar). An obstacle surface is the same idea for a wall
// in the middle of the grid: the solid cell next to the fluid plays the role of the ghost cell. A solid cell
// can have several fluid neighbours (edges and corners of the obstacle), so it takes their mean.
void extendIntoSolids(Field3D& field, const ObstacleLists& obstacles) {
    float* data = field.data();
    for (std::size_t b = 0; b < obstacles.boundarySolid.size(); ++b) {
        float sum = 0.0f;
        for (std::uint32_t n = obstacles.neighbourStart[b]; n < obstacles.neighbourStart[b + 1]; ++n)
            sum += data[obstacles.neighbour[n]];
        data[obstacles.boundarySolid[b]] = sum * obstacles.neighbourWeight[b];
    }
}

void setInSolids(Field3D& field, float value, const ObstacleLists& obstacles) {
    float* data = field.data();
    for (const std::uint32_t cell : obstacles.solid) data[cell] = value;
}

// Velocity in solid cells: no flow through the obstacle surface.
//
// Deep inside an obstacle the velocity is simply 0. The solid cells NEXT TO the fluid get the same rule the
// ghost layer gets at the box walls (setBoundary, VelocityX/Y/Z; Stam 2003, set_bnd): the velocity component
// normal to the surface is the NEGATIVE of the fluid neighbour's, the other components are copied. The
// surface lies half-way between the two cells, so the normal velocity there, their mean, is exactly 0.
//
// Just writing 0 into those cells is not enough on this grid: the divergence is a central difference,
// ( u(i+1) - u(i-1) ) / 2, so a zero in solid cell i+1 would constrain cell i-1 and leave cell i, the one
// touching the obstacle, free to blow straight into it (measured: docs/plan/OBSTACLES.md, section 4).
//
// A solid cell with several fluid neighbours (edges, corners) takes the mean of what each neighbour asks for.
void reflectVelocityIntoSolids(Field3D& u, Field3D& v, Field3D& w, const ObstacleLists& obstacles) {
    setInSolids(u, 0.0f, obstacles);
    setInSolids(v, 0.0f, obstacles);
    setInSolids(w, 0.0f, obstacles);
    float* component[3] = {u.data(), v.data(), w.data()};
    // D23: the inside of a moving body moves with it.
    for (const std::uint32_t cell : obstacles.movingSolid)
        for (int c = 0; c < 3; ++c) component[c][cell] = obstacles.bodyVelocity[c];
    for (std::size_t b = 0; b < obstacles.boundarySolid.size(); ++b) {
        float sum[3] = {0.0f, 0.0f, 0.0f};
        for (std::uint32_t n = obstacles.neighbourStart[b]; n < obstacles.neighbourStart[b + 1]; ++n) {
            const std::uint32_t from = obstacles.neighbour[n];
            const int           axis = obstacles.neighbourAxis[n];
            for (int c = 0; c < 3; ++c) sum[c] += (c == axis) ? -component[c][from] : component[c][from];
            // D23: on a moving surface the mean of the two cells must be the body's normal velocity U, not 0:
            // (u_solid + u_fluid) / 2 = U  gives  u_solid = 2 U - u_fluid.
            if (!obstacles.boundaryMoving.empty() && obstacles.boundaryMoving[b])
                sum[axis] += 2.0f * obstacles.bodyVelocity[axis];
        }
        const std::uint32_t cell = obstacles.boundarySolid[b];
        for (int c = 0; c < 3; ++c) component[c][cell] = sum[c] * obstacles.neighbourWeight[b];
    }
}

void enforceSolidVelocity(SmokeState& s, const ObstacleLists& obstacles) {
    reflectVelocityIntoSolids(s.u, s.v, s.w, obstacles);
    if (obstacles.touchesWall) setVelocityBoundary(s);
}

// No smoke and no heat inside an obstacle.
void clearSolidScalars(SmokeState& s, float ambientTemperature, const ObstacleLists& obstacles) {
    setInSolids(s.density, 0.0f, obstacles);
    setInSolids(s.temperature, ambientTemperature, obstacles);
    if (obstacles.touchesWall) {
        setBoundary(s.density, BoundaryKind::Scalar);
        setBoundary(s.temperature, BoundaryKind::Scalar);
    }
}

// Porous cells resist the flow with a force proportional to the velocity, du/dt = -sigma * u. Solved
// implicitly over one step, u_new = u / (1 + dt * sigma), which can never overshoot or change the sign of u,
// whatever dt and sigma are.
void applyPorousDrag(SmokeState& s, float dt, const ObstacleLists& obstacles) {
    if (obstacles.porous.empty() || !(obstacles.porousDrag > 0.0f)) return;
    const float factor = 1.0f / (1.0f + dt * obstacles.porousDrag);
    float* u = s.u.data();
    float* v = s.v.data();
    float* w = s.w.data();
    for (const std::uint32_t cell : obstacles.porous) {
        u[cell] *= factor;
        v[cell] *= factor;
        w[cell] *= factor;
    }
    if (obstacles.touchesWall) setVelocityBoundary(s);
}

// Optional: porous cells keep part of the smoke that passes, d(rho)/dt = -phi * rho, same implicit form.
void applyPorousFilter(SmokeState& s, float dt, const ObstacleLists& obstacles) {
    if (obstacles.porous.empty() || !(obstacles.porousDensityFilter > 0.0f)) return;
    const float factor = 1.0f / (1.0f + dt * obstacles.porousDensityFilter);
    float* density = s.density.data();
    for (const std::uint32_t cell : obstacles.porous) density[cell] *= factor;
    if (obstacles.touchesWall) setBoundary(s.density, BoundaryKind::Scalar);
}

namespace {

// Is this float index in the ghost layer (or the row padding)?
bool isGhost(const Field3D& f, std::size_t index) {
    const std::size_t sJ = static_cast<std::size_t>(f.strideJ()), sK = static_cast<std::size_t>(f.strideK());
    const int i = static_cast<int>(index % sJ) - static_cast<int>(f.index(0, 0, 0));
    const int j = static_cast<int>((index % sK) / sJ);
    const int k = static_cast<int>(index / sK);
    const GridSize g = f.size();
    return i < 1 || j < 1 || k < 1 || i > g.nx || j > g.ny || k > g.nz;
}

} // namespace

void applyOutflow(SmokeState& s, float ambientTemperature, float dt, const ObstacleLists& obstacles) {
    if (obstacles.outflow.empty() || !(obstacles.outflowRate > 0.0f)) return;
    const float factor = 1.0f / (1.0f + dt * obstacles.outflowRate);
    float* density     = s.density.data();
    float* temperature = s.temperature.data();
    for (const std::uint32_t cell : obstacles.outflow) {
        density[cell] *= factor;
        temperature[cell] = ambientTemperature + (temperature[cell] - ambientTemperature) * factor;
    }
    setBoundary(s.density, BoundaryKind::Scalar);
    setBoundary(s.temperature, BoundaryKind::Scalar);
}

// A body moves by about a cell per step, so the strip it leaves behind is thin; a few passes inwards from the
// fluid fill it. The values of a pass are written after the pass, so the result does not depend on the order.
void fillUncoveredCells(SmokeState& s, const ObstacleLists& before, const ObstacleLists& after) {
    const std::ptrdiff_t sJ = s.density.strideJ(), sK = s.density.strideK();
    const std::ptrdiff_t offsets[6] = {-1, 1, -sJ, sJ, -sK, sK};

    std::vector<std::uint32_t> open;
    for (const std::uint32_t cell : before.solid)
        if (!after.isSolid[cell]) open.push_back(cell);
    if (open.empty()) return;

    std::vector<std::uint8_t> unknown = before.isSolid;  // solid now or just uncovered: no usable value
    for (const std::uint32_t cell : after.solid) unknown[cell] = 1;
    for (const std::uint32_t cell : open) {
        s.u.data()[cell] = before.bodyVelocity[0];
        s.v.data()[cell] = before.bodyVelocity[1];
        s.w.data()[cell] = before.bodyVelocity[2];
    }

    struct Filled {
        std::uint32_t cell;
        float         density, temperature;
    };
    for (int pass = 0; pass < 4 && !open.empty(); ++pass) {
        std::vector<Filled>        filled;
        std::vector<std::uint32_t> rest;
        for (const std::uint32_t cell : open) {
            float d = 0.0f, t = 0.0f;
            int   n = 0;
            for (const std::ptrdiff_t o : offsets) {
                // A ghost neighbour is only a copy of this very cell: not a value to learn from.
                const std::size_t from = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(cell) + o);
                if (unknown[from] || isGhost(s.density, from)) continue;
                d += s.density.data()[from];
                t += s.temperature.data()[from];
                ++n;
            }
            if (n > 0) filled.push_back({cell, d / static_cast<float>(n), t / static_cast<float>(n)});
            else rest.push_back(cell);
        }
        for (const Filled& f : filled) {
            s.density.data()[f.cell]     = f.density;
            s.temperature.data()[f.cell] = f.temperature;
            unknown[f.cell]              = 0;
        }
        open.swap(rest);
    }
    setBoundary(s.density, BoundaryKind::Scalar);
    setBoundary(s.temperature, BoundaryKind::Scalar);
    setVelocityBoundary(s);
}

} // namespace smoke::serial
