#pragma once

#include <algorithm>
#include <array>

namespace smoke::gpu {

/// The air inside one straight duct along x: friction on its walls, heat lost to them and, if it has one, its fan (D43, shaders/ducts.glsl and duct_cooling.glsl;
/// the sources of the formulas are in GPU/README.md, section 13). The walls themselves are ordinary solid cells.
struct DuctAir {
    std::array<int, 3> first{1, 1, 1}, last{0, 0, 0};  ///< cells of the air inside, both included
    float cellSize  = 0.1f;   ///< metres
    float diameter  = 1.0f;   ///< metres: the hydraulic diameter, 4 * area / perimeter
    float roughness = 0.0f;   ///< metres; 0 = smooth walls, which still have friction

    // The fan pushes the cells from fanFirst to fanLast (along x) with  p = fanPressure * (1 - (Q / fanFlow)^2).
    int   fanFirst = 1, fanLast = 0;  ///< no cells = no fan
    int   flowAt = 1;                 ///< the fan reads its flow Q between the cells flowAt and flowAt + 1, away from its own ends:
                                      ///< the flow is uneven by some percent there, and 1 % of Q can be 10 % of the pressure
    float fanDirection = 1.0f;        ///< +1 = along +x, -1 = along -x
    float fanPressure  = 0.0f;        ///< Pa, with no flow
    float fanFlow      = 1.0f;        ///< m^3/s, with no resistance
};

/// Pa that the fan gives at this flow (m^3/s, + = along +x), as in shaders/ducts.glsl. 0 without a fan.
inline float fanPressureAt(const DuctAir& d, float flow) {
    if (d.fanLast < d.fanFirst) return 0.0f;
    const float share = std::clamp(flow * d.fanDirection / d.fanFlow, 0.0f, 1.0f);
    return d.fanPressure * (1.0f - share * share);
}

inline constexpr int   kMaxDucts     = 4;
inline constexpr float kAirDensity   = 1.204f;     ///< kg/m^3, 20 degrees C: the data sheet of the fan
// Cengel, table A-9, air at 1 atm and 20 degrees C.
inline constexpr float kAirViscosity    = 1.516e-5f;  ///< m^2/s, kinematic
inline constexpr float kAirConductivity = 0.02514f;   ///< W/(m K)
inline constexpr float kAirHeat         = 1007.0f;    ///< J/(kg K), cp
inline constexpr float kAirPrandtl      = 0.7309f;

} // namespace smoke::gpu
