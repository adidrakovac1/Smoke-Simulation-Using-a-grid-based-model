#include "Multigrid.h"

#include <glad/glad.h>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace smoke::gpu {

namespace {

constexpr int kCoarsestCells = 4;

void setSize(const GridKernel& k, const char* name, const GridSize& g) {
    glUniform3i(k.uniform(name), g.nx, g.ny, g.nz);
}

} // namespace

Multigrid::Multigrid(GpuPath path) : path_(path) {
    const auto load = [&](GridKernel& kernel, const char* file, CellFormat output) {
        std::string error;
        if (!kernel.load(file, path_, output, error)) throw std::runtime_error("Multigrid: " + error);
    };
    load(faces_, "mg_faces.glsl", CellFormat::RGBA);
    load(coarsenFaces_, "mg_coarsen_faces.glsl", CellFormat::RGBA);
    load(smooth_, "mg_smooth.glsl", CellFormat::R);
    load(residualFine_, "mg_residual_fine.glsl", CellFormat::R);
    load(residual_, "mg_residual.glsl", CellFormat::R);
    load(restrict_, "mg_restrict.glsl", CellFormat::R);
    load(balance_, "mg_balance.glsl", CellFormat::R);
    load(correct_, "mg_correct.glsl", CellFormat::R);
}

void Multigrid::build(const GridSize& grid, const FieldTexture& cells) {
    if (levels_.empty() || !(levels_[0]->size == grid)) {
        levels_.clear();
        for (GridSize g = grid;; g = {(g.nx + 1) / 2, (g.ny + 1) / 2, (g.nz + 1) / 2}) {
            auto level  = std::make_unique<Level>();
            level->size = g;
            level->faces.allocate(g, CellFormat::RGBA);
            level->residual.allocate(g);
            if (!levels_.empty()) {
                level->error.allocate(g);
                level->errorScratch.allocate(g);
                level->rhs.allocate(g);
            }
            levels_.push_back(std::move(level));
            if (std::max({g.nx, g.ny, g.nz}) <= kCoarsestCells) break;
        }
    }
    faces_.use();
    faces_.setInput("cells", 0, cells);
    faces_.run(levels_[0]->faces, CellBox::all(levels_[0]->faces));
    for (std::size_t n = 1; n < levels_.size(); ++n) {
        coarsenFaces_.use();
        coarsenFaces_.setInput("fine", 0, levels_[n - 1]->faces);
        setSize(coarsenFaces_, "fineSize", levels_[n - 1]->size);
        coarsenFaces_.run(levels_[n]->faces, CellBox::all(levels_[n]->faces));
    }
}

const FieldTexture& Multigrid::residual(const FieldTexture& pressure, const FieldTexture& divergence,
                                        const FieldTexture& cells, bool ownEquation) {
    FieldTexture& r = levels_[0]->residual;
    if (ownEquation) {
        computeResidual(*levels_[0], pressure, divergence);
        return r;
    }
    residualFine_.use();
    residualFine_.setInput("pressure", 0, pressure);
    residualFine_.setInput("divergence", 1, divergence);
    residualFine_.setInput("cells", 2, cells);
    residualFine_.run(r, CellBox::all(r));
    return r;
}

void Multigrid::computeResidual(Level& level, const FieldTexture& p, const FieldTexture& rhs) {
    residual_.use();
    residual_.setInput("pressure", 0, p);
    residual_.setInput("rhs", 1, rhs);
    residual_.setInput("faces", 2, level.faces);
    residual_.run(level.residual, CellBox::all(level.residual));
}

void Multigrid::restrictInto(Level& coarse, const Level& fine) {
    restrict_.use();
    restrict_.setInput("residual", 0, fine.residual);
    setSize(restrict_, "fineSize", fine.size);
    restrict_.run(coarse.rhs, CellBox::all(coarse.rhs));
}

void Multigrid::smooth(FieldTexture& p, FieldTexture& scratch, const FieldTexture& rhs, const FieldTexture& faces,
                       int iterations, float omega) {
    for (int sweep = 0; sweep < 2 * iterations; ++sweep) {
        smooth_.use();
        smooth_.setInput("pressure", 0, p);
        smooth_.setInput("rhs", 1, rhs);
        smooth_.setInput("faces", 2, faces);
        smooth_.set("colour", sweep & 1);
        smooth_.set("omega", omega);
        smooth_.run(scratch, CellBox::all(scratch));
        p.swap(scratch);
    }
}

void Multigrid::correct(FieldTexture& p, FieldTexture& scratch, const Level& coarse) {
    correct_.use();
    correct_.setInput("pressure", 0, p);
    correct_.setInput("coarse", 1, coarse.error);
    correct_.setInput("coarseFaces", 2, coarse.faces);
    correct_.run(scratch, CellBox::all(scratch));
    p.swap(scratch);
}

// Solves A error = rhs approximately on coarse level `index`.
void Multigrid::descend(std::size_t index, const PressureSettings& settings) {
    Level& level = *levels_[index];
    level.error.fill(0.0f);
    if (index + 1 == levels_.size()) {
        balance_.use();
        balance_.setInput("rhs", 0, level.rhs);
        balance_.setInput("faces", 1, level.faces);
        balance_.run(level.residual, CellBox::all(level.residual));  // residual is free here: use it as the second copy
        level.rhs.swap(level.residual);
        smooth(level.error, level.errorScratch, level.rhs, level.faces, settings.coarsestSmooth, settings.omega);
        return;
    }
    smooth(level.error, level.errorScratch, level.rhs, level.faces, settings.preSmooth, settings.omega);
    computeResidual(level, level.error, level.rhs);
    restrictInto(*levels_[index + 1], level);
    descend(index + 1, settings);
    correct(level.error, level.errorScratch, *levels_[index + 1]);
    smooth(level.error, level.errorScratch, level.rhs, level.faces, settings.postSmooth, settings.omega);
}

void Multigrid::cycle(FieldTexture& pressure, FieldTexture& scratch, const FieldTexture& divergence,
                      const PressureSettings& settings) {
    const FieldTexture& faces = levels_[0]->faces;
    smooth(pressure, scratch, divergence, faces, settings.preSmooth, settings.omega);
    if (levels_.size() > 1) {
        computeResidual(*levels_[0], pressure, divergence);
        restrictInto(*levels_[1], *levels_[0]);
        descend(1, settings);
        correct(pressure, scratch, *levels_[1]);
    }
    smooth(pressure, scratch, divergence, faces, settings.postSmooth, settings.omega);
}

} // namespace smoke::gpu
