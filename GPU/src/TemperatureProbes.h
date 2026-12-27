#pragma once

#include "smokegpu/DuctAir.h"

#include <array>
#include <vector>

namespace smoke::gpu {

class FieldTexture;

/// Reads the temperature of a few cells, and the flow through the ducts, without making the CPU wait for the GPU: the values are copied to a buffer, and
/// fetched in a later step, when the GPU says that they are there. Needs a current OpenGL 4.1+ context.
class TemperatureProbes {
public:
    TemperatureProbes() = default;
    ~TemperatureProbes();
    TemperatureProbes(const TemperatureProbes&)            = delete;
    TemperatureProbes& operator=(const TemperatureProbes&) = delete;

    void set(const std::vector<std::array<int, 3>>& cells);  ///< the same cells again: nothing happens
    /// Once per step: takes values that have arrived, and every kEvery steps asks for new ones. Changes the read framebuffer.
    void update(const FieldTexture& scalars, const FieldTexture& velocity, const std::vector<DuctAir>& ducts);
    void forget();  ///< the values, also those on their way: the simulation starts again
    const std::vector<float>& values() const { return values_; }  ///< empty until the first ones arrive
    /// m^3/s in each duct where its fan reads it (DuctAir::flowAt), + = along +x. Empty like values(), and when the number of ducts changes.
    const std::vector<float>& flows() const { return flows_; }

private:
    static constexpr int kEvery = 10;

    std::vector<std::array<int, 3>> cells_;
    std::vector<float>              values_, flows_;
    std::vector<DuctAir>            asked_;  // the ducts of the values on their way
    unsigned framebuffer_ = 0, buffer_ = 0;
    void*    fence_       = nullptr;  // GLsync; null = nothing on its way
    int      steps_       = 0;
};

} // namespace smoke::gpu
