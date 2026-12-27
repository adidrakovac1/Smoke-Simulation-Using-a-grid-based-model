#pragma once

#include "smoke/GridSize.h"
#include "smoke/Obstacles.h"
#include "smoke/SmokeParams.h"
#include "smokegpu/DuctAir.h"

#include <array>
#include <cstddef>
#include <vector>

namespace smoke::scenes {

/// The building scene (decision D31): a fire in a two-storey building. One description in metres is used for the
/// picture (viz/src/BuildingScene.cpp), for the obstacles, and by the measuring programs, which run the same scene on
/// the CPU too. It uses only the public headers of the solver, no OpenGL.
///
/// Furniture, sources and fans are here only where they start. In the picture they are objects that the user moves, adds
/// and removes (D33), with the furniture models of the house; the measuring programs keep the simple blocks of this file,
/// so their numbers stay comparable.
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
    Rail,       ///< only drawn: thinner than a cell
    Duct        ///< sheet metal of the ventilation, see buildingDucts()
};

struct Block {
    Part part;
    Vec3 lo, hi;
};

struct Window {
    Vec3 lo, hi;  ///< the opening, as thick as the wall
    int  storey;  ///< 0 or 1
};

/// The ventilation of the ground floor (D43): two straight ducts under the ceiling, from the burning kitchen over the living
/// room to the store and on through the east wall, and back. Two, because the air is incompressible: a room with closed doors
/// and windows takes in only as much air as it can give back. They cross the walls between the rooms, away from every door.
/// Behind the grille of the store each has a flap. Closed: the air goes round between the kitchen and the store and carries
/// the smoke there. Open (and the store closed): the smoke leaves the building and fresh air comes into the kitchen.
struct Grille {
    const char* name;
    float       from, to;  ///< the opening in the bottom of the duct, along x, as wide as the duct
    /// In the end of the duct instead, right under the ceiling, where the smoke is. The air goes straight in; around the edge of
    /// an opening in the bottom it turns sharply, and there the rule for the walls adds air (GPU/README.md, section 13).
    bool        atEnd = false;
};
struct Duct {
    const char*           name;
    Vec3                  lo, hi;    ///< the air inside; the ceiling is its top, hi.x the open end outside
    float                 flap;      ///< the flap is from here to here + kDuctWall, along x
    int                   flow;      ///< +1 = along +x, -1 = along -x
    std::array<Grille, 3> grilles;   ///< kitchen, living room, store
};
inline constexpr float kDuctWall = 0.2f;  ///< metres: two cells, as every wall
const std::array<Duct, 2>& buildingDucts();

/// A damper in each duct where it goes through the wall of the kitchen. Automatic: a fire damper that a fusible link closes at
/// kFuseCelsius, but only while the air goes round. With the exhaust it stays open, as dampers that serve the room with the fire
/// must (EN 12101-8). Once closed it stays so until somebody opens it (GPU/README.md, section 13).
enum class Damper { Open, Closed, Automatic };
inline constexpr float kDamperFrom = -3.8f, kDamperTo = -3.6f;  ///< metres along x
inline constexpr float kFuseCelsius = 72.0f;                    ///< the usual fusible link: Swegon FD25, TROX FKRS-EU
inline constexpr float kRoomCelsius = 20.0f;                    ///< what the ambient temperature of the solver stands for

struct Ventilation {
    bool on = false;  ///< the ducts exist; off for the measuring programs, so that their numbers stay comparable
    /// Per duct and grille, true = open. The living room is only passed through at the start.
    std::array<std::array<bool, 3>, 2> open{{{true, false, true}, {true, false, true}}};
    bool outside = false;  ///< both flaps are open
    bool fan     = true;   ///< the fans in the ducts, buildingDuctAir(); they stand still while the dampers are closed
    Damper damper = Damper::Automatic;  ///< of both ducts
    bool tripped  = false;              ///< a fusible link has melted; set to false to open the dampers again

    bool dampersClosed() const { return damper == Damper::Closed || (damper == Damper::Automatic && tripped && !outside); }

    /// The two ways to use it: true = smoke out and fresh air in, false = round between the kitchen and the store.
    void setExhaust(bool exhaust) {
        outside = exhaust;
        for (auto& duct : open) duct = {true, false, !exhaust};
    }
};
/// The sheet metal of one duct, closed grilles and flaps included: what the solver sees as solid and what is drawn.
std::vector<Block> buildingDuctBlocks(const Ventilation& ventilation, std::size_t duct);

/// The fan in the duct for the smoke, above the living room, blows towards the store and the outside. Systemair MUB 042
/// 500EV, 230 V: the greatest flow is from its data sheet, the pressure with no flow is read off its curve there.
inline constexpr float kDuctFanFlow     = 2.088f;  ///< m^3/s
inline constexpr float kDuctFanPressure = 511.0f;  ///< Pa
/// Where it pushes, metres along x. Longer than the real fan (0.7 m): the air moves with the force of a step before the pressure is
/// solved, and so a part of the push is lost, about  dt^2 * acceleration / length  (GPU/README.md, section 13).
inline constexpr float kDuctFanFrom = -3.0f, kDuctFanTo = -1.0f;
/// With the exhaust a second, equal fan in the duct for fresh air blows towards the kitchen. Without it hot smoke also leaves through that
/// duct when the doors are open: the kitchen then takes its air through the door, and nothing holds the smoke back (smoke_gpu_duct, 8).
inline constexpr float kFreshFanFrom = 1.0f, kFreshFanTo = 3.0f;
inline constexpr float kDuctRoughness = 0.00009f;  ///< metres, galvanized steel
/// The cells of the two fusible links, for GpuSolver::setProbes(): under the ceiling of each duct, right before the damper on the
/// side of the kitchen. Empty while the ventilation is off.
std::vector<std::array<int, 3>> buildingFuses(const Ventilation& ventilation, const GridSize& grid);
/// Temperature of the solver in degrees C. The solver has no unit for it, but its buoyancy is an acceleration, and that of warm air
/// is g (T - T0) / T0. Only for moderate temperatures: this rule is linear, inside a flame it is far too simple.
float buildingCelsius(float temperature, const SmokeParams& params, const GridSize& grid);
/// Melts the fusible links when one of these temperatures (degrees C) is too high. One is enough for both dampers: through the
/// other duct the smoke would go on. True when the dampers have just closed: the obstacles must be made again.
bool updateBuildingDampers(Ventilation& ventilation, const std::vector<float>& fuseCelsius);
/// Friction in both ducts and the fans, for GpuSolver::ducts(). Empty while the ventilation is off.
std::vector<gpu::DuctAir> buildingDuctAir(const Ventilation& ventilation, const GridSize& grid);

/// Everything that can change while the scene runs.
struct BuildingState {
    std::array<bool, 2> windowsOpen{false, true};  ///< per storey; the main door is always open
    float               door     = 1.0f;           ///< fire door of the burning room: 1 = open, 0 = closed
    float               doorGoal = 1.0f;           ///< it slides towards this
    std::array<bool, 3> sources{true, true, false};
    std::array<bool, 2> fans{true, true};
    Ventilation         ventilation;
};

struct SourcePlace {
    Vec3  centre;
    float radius, density, temperature;  ///< metres, amount per second
};
inline constexpr float kSourceSoftEdge = 0.7f;

/// Middle of an opening in a wall, for aiming fans.
struct Opening {
    Vec3 centre;
    int  storey;
};

struct FanPlace {
    Vec3  face;          ///< centre of the fan's face
    float radius, reach, speed;  ///< metres, metres, m/s; both fans blow along +x
};

const std::vector<Block>&  buildingBlocks();
const std::vector<Window>& buildingWindows();
const std::array<FanPlace, 2>& buildingFans();
const std::array<SourcePlace, 3>& buildingSources();
const std::vector<Opening>&       buildingDoorways();  ///< at fan height
/// The part of the inside where people and furniture can be: from .. to on this storey.
void buildingInside(int storey, Vec3& from, Vec3& to);
Block buildingDoor(const BuildingState& state);

GridSize buildingGrid(float cellMetres);
/// Multigrid cycles per step that this building needs: 1 on the 0.1 m grid, 2 on a finer one. With 1 the finer grid is unstable:
/// the air reaches 30 m/s and more within 60 steps, with or without the ducts (GPU/README.md, section 13).
int buildingCycles(const GridSize& grid);
/// Solver settings and sources, fans for this state. The pressure solver is the one of the visualization (D20).
void buildingParams(const BuildingState& state, const GridSize& grid, SmokeParams& params);
/// Everything except the door; without furniture only the building itself.
void buildingObstacles(const BuildingState& state, const GridSize& grid, ObstacleGrid& out, bool furniture = true);
/// Wood, fabric and appliances: the blocks that are furniture.
bool isFurniture(Part part);
/// Adds the door. doorVelocity: along x in m/s, 0 = standing still.
void addBuildingDoor(const BuildingState& state, float doorVelocity, ObstacleGrid& grid);
/// One time step of the sliding door. Returns its velocity in m/s, 0 when it did not move.
float moveBuildingDoor(BuildingState& state, float dt);

/// Every sliding door of the building, for the picture (D35): each room, the stairs on both storeys and the main door.
/// Number 0 is the fire door above, the only one that the measuring programs use.
struct Door {
    const char* name;
    int         storey;
    Block       closed;    ///< the leaf when the door is closed
    int         axis;      ///< it slides along this axis (0 = x, 2 = z), towards + to open
    float       travel;    ///< metres
    bool        fireDoor;  ///< only its colour
};
const std::vector<Door>& buildingDoors();
extern const float kDoorMiddle;  ///< above the floor of its storey, metres; the neutral plane of the gaps
struct DoorState {
    float open = 1.0f, goal = 1.0f;  ///< 1 = open, 0 = closed
    bool  moving = false;            ///< in the last step
};
Block buildingDoorLeaf(const Door& door, float open);
/// One time step of the doors. ObstacleGrid has one velocity, so only doors that slide the same way move together; the
/// others wait. Returns that velocity in m/s. A door that arrives in this step may move a little less than that.
Vec3 moveBuildingDoors(std::vector<DoorState>& states, float dt);
/// Adds the doors. leaking: a closed door has a gap at the top and the sides, one row of gap cells (smoke::gpu::Gap) at the edge
/// of the opening. Smoke comes through above the middle of the door, most at the top.
void addBuildingDoors(const std::vector<DoorState>& states, bool leaking, const Vec3& velocity, ObstacleGrid& grid);

} // namespace smoke::scenes
