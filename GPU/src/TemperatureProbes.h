#pragma once

#include <array>
#include <vector>

namespace smoke::gpu {

class FieldTexture;

/// Reads the temperature of a few cells without making the CPU wait for the GPU: the values are copied to a buffer, and
/// fetched in a later step, when the GPU says that they are there. Needs a current OpenGL 4.1+ context.
class TemperatureProbes {
public:
    TemperatureProbes() = default;
    ~TemperatureProbes();
    TemperatureProbes(const TemperatureProbes&)            = delete;
    TemperatureProbes& operator=(const TemperatureProbes&) = delete;

    void set(const std::vector<std::array<int, 3>>& cells);  ///< the same cells again: nothing happens
    /// Once per step: takes values that have arrived, and every kEvery steps asks for new ones. Changes the read framebuffer.
    void update(const FieldTexture& scalars);
    void forget();  ///< the values, also those on their way: the simulation starts again
    const std::vector<float>& values() const { return values_; }  ///< empty until the first ones arrive

private:
    static constexpr int kEvery = 10;

    std::vector<std::array<int, 3>> cells_;
    std::vector<float>              values_;
    unsigned framebuffer_ = 0, buffer_ = 0;
    void*    fence_       = nullptr;  // GLsync; null = nothing on its way
    int      steps_       = 0;
};

} // namespace smoke::gpu
