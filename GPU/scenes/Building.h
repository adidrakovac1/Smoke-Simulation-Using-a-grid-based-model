#pragma once

#include "smoke/GridSize.h"
#include "smoke/Obstacles.h"
#include "smoke/SmokeParams.h"

#include <array>
#include <vector>

namespace smoke::scenes {

/// The building scene (decision D31): a fire in a two-storey building. One description in metres is used for the
/// picture (viz/src/BuildingScene.cpp), for the obstacles, and by the measuring programs, which run the same scene on
/// the CPU too. It uses only the public headers of the solver, no OpenGL.
///
///   Both floors: a corridor along x, three rooms on the south side (-z), two on the north side and the stairwell
///   between them. The only way up for the smoke is the opening above the stairs.
///
/// Every wall is 0.2 m thick, two cells of the default 0.1 m grid: pressure leaks through thinner walls
/// (docs/plan/OBSTACLES.md, section 5).
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

inline constexpr Vec3  kBuildingBoxMin{-12.0f, 0.0f, -9.6f};  // the solver box: the building and 1 m of open air
inline constexpr Vec3  kBuildingBoxSize{24.0f, 6.4f, 19.2f};
inline constexpr float kStorey = 3.2f;                        // floor to floor, the slab (0.2 m) included

enum class Part {
    Floor,      ///< ground slab (below the box, only drawn)
    Slab,       ///< between the storeys
    Stairs,
    OuterWall,
    InnerWall,
    Roof,
    Wood,       ///< furniture
    Fabric,
    Appliance,
    Rail        ///< only drawn: thinner than a cell
};

struct Block {
    Part part;
    Vec3 lo, hi;
};

struct Window {
    Vec3 lo, hi;  ///< the opening, as thick as the wall
    int  storey;  ///< 0 or 1
};

/// Everything that can change while the scene runs.
struct BuildingState {
    std::array<bool, 2> windowsOpen{false, true};  ///< per storey; the main door is always open
    float               door     = 1.0f;           ///< fire door of the burning room: 1 = open, 0 = closed
    float               doorGoal = 1.0f;           ///< it slides towards this
    std::array<bool, 3> sources{true, true, false};
    std::array<bool, 2> fans{true, true};
};

struct FanPlace {
    Vec3  face;          ///< centre of the fan's face
    float radius, reach, speed;  ///< metres, metres, m/s; both fans blow along +x
};

const std::vector<Block>&  buildingBlocks();
const std::vector<Window>& buildingWindows();
const std::array<FanPlace, 2>& buildingFans();
/// The burning place of source n (centre, radius in metres).
Vec3  buildingSource(int n, float& radius);
Block buildingDoor(const BuildingState& state);

GridSize buildingGrid(float cellMetres);
/// Solver settings and sources, fans for this state. The pressure solver is the one of the visualization (D20).
void buildingParams(const BuildingState& state, const GridSize& grid, SmokeParams& params);
/// Everything except the door.
void buildingObstacles(const BuildingState& state, const GridSize& grid, ObstacleGrid& out);
/// Adds the door. doorVelocity: along x in m/s, 0 = standing still.
void addBuildingDoor(const BuildingState& state, float doorVelocity, ObstacleGrid& grid);
/// One time step of the sliding door. Returns its velocity in m/s, 0 when it did not move.
float moveBuildingDoor(BuildingState& state, float dt);

} // namespace smoke::scenes
