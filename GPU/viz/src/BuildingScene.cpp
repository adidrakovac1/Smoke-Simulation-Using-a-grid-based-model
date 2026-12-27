// The building scene, part 1: set-up, the simulation step and drawing.
#include "BuildingScene.h"

#include "smoke/SmokeSolver.h"
#include "smokeviz/MeshBuild.h"
#include "smokeviz/Screenshot.h"
#include "smokeviz/SolverSetup.h"

#include "assets/AssetImporter.h"
#include "core/IInputProvider.h"
#include "core/Material.h"
#include "core/Mesh.h"
#include "core/ShaderProgram.h"
#include "scene/LightBuilder.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

using namespace smoke::scenes;

namespace {

// 0.1 m: walls two cells thick; 1/15 m: three cells.
constexpr float kCells[] = {0.1f, 1.0f / 15.0f};
constexpr glm::vec3 kFanFace{0.10f, 1.10f, 0.0f};  // centre of the fan's face in fan.obj (HouseScene.cpp)

glm::vec3 vec(const Vec3& v) { return {v.x, v.y, v.z}; }

struct Soup {
    std::vector<glm::vec3>     positions;
    std::vector<std::uint32_t> indices;

    void Add(const Vec3& lo, const Vec3& hi) {
        const auto base = static_cast<std::uint32_t>(positions.size());
        for (int n = 0; n < 8; ++n) positions.push_back({n & 1 ? hi.x : lo.x, n & 2 ? hi.y : lo.y, n & 4 ? hi.z : lo.z});
        for (const std::uint32_t v : {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                      2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5})
            indices.push_back(base + v);
    }
    std::shared_ptr<Mesh> Build(const char* name) const { return smokeviz::BuildFlatMesh(positions, indices, false, name); }
};

// The jet of a fan along +x, in metres from its face (HouseScene::BuildFanRegionMesh).
std::shared_ptr<Mesh> BuildFanCone(const smokeviz::FanSettings& fan) {
    constexpr std::uint32_t    kSegments = 24;
    const float                far = fan.radius + fan.spread * fan.reach;
    std::vector<glm::vec3>     positions;
    std::vector<std::uint32_t> indices;
    for (std::uint32_t s = 0; s < kSegments; ++s) {
        const float a = 2.0f * 3.14159265f * static_cast<float>(s) / static_cast<float>(kSegments);
        positions.push_back({0.0f, fan.radius * std::cos(a), fan.radius * std::sin(a)});
        positions.push_back({fan.reach, far * std::cos(a), far * std::sin(a)});
        const std::uint32_t n = (s + 1) % kSegments, c = 2 * kSegments;
        indices.insert(indices.end(), {2 * s, 2 * n, 2 * n + 1, 2 * s, 2 * n + 1, 2 * s + 1, c, 2 * n, 2 * s, c + 1, 2 * s + 1, 2 * n + 1});
    }
    positions.push_back({0.0f, 0.0f, 0.0f});
    positions.push_back({fan.reach, 0.0f, 0.0f});
    return smokeviz::BuildFlatMesh(positions, indices, true, "FanReach");
}

// How a door looks: one leaf, or two when it is wide. a = along the wall, y = up, c = across the wall.
struct DoorLook {
    Soup frame, panels, metal, casing;  // the first three slide, the casing stays in the opening

    void Build(const Door& door) {
        const Vec3 &lo = door.closed.lo, &hi = door.closed.hi;
        const bool  x  = door.axis == 0;
        const float a0 = x ? lo.x : lo.z, a1 = x ? hi.x : hi.z, c0 = x ? lo.z : lo.x, c1 = x ? hi.z : hi.x;
        const auto  box = [&](Soup& soup, float a, float b, float y0, float y1, float c, float d) {
            if (x) soup.Add({a, lo.y + y0, c}, {b, lo.y + y1, d});
            else soup.Add({c, lo.y + y0, a}, {d, lo.y + y1, b});
        };
        const float height = hi.y - lo.y - 0.02f, middle = 0.5f * (c0 + c1);
        const int   leaves = a1 - a0 > 2.5f ? 2 : 1;
        for (int n = 0; n < leaves; ++n) {
            const float w = (a1 - a0) / static_cast<float>(leaves);
            const float a = a0 + w * static_cast<float>(n) + 0.01f, b = a + w - 0.02f;
            box(panels, a + 0.05f, b - 0.05f, 0.05f, height - 0.05f, middle - 0.03f, middle + 0.03f);
            const float front = middle - 0.06f, back = middle + 0.06f, stile = 0.14f;
            box(frame, a, a + stile, 0.02f, height, front, back);
            box(frame, b - stile, b, 0.02f, height, front, back);
            for (const auto& [from, to] : {std::pair{0.02f, 0.25f}, {1.00f, 1.14f}, {2.08f, 2.20f}, {height - 0.12f, height}})
                box(frame, a + stile, b - stile, from, to, front, back);
            // The handle on both faces, at the free edge: where the leaves meet, or where a single leaf closes.
            const bool  left = leaves == 1 || n == 1;
            const float edge = left ? a + 0.07f : b - 0.07f, grip = left ? edge + 0.16f : edge - 0.16f;
            for (const float side : {-1.0f, 1.0f}) {
                const float face = middle + side * 0.06f;
                box(metal, edge - 0.03f, edge + 0.03f, 0.95f, 1.20f, std::min(face, face + side * 0.015f), std::max(face, face + side * 0.015f));
                box(metal, std::min(edge, grip), std::max(edge, grip), 1.08f, 1.11f, std::min(face + side * 0.04f, face + side * 0.07f),
                    std::max(face + side * 0.04f, face + side * 0.07f));
                box(metal, edge - 0.015f, edge + 0.015f, 1.08f, 1.11f, std::min(face, face + side * 0.07f), std::max(face, face + side * 0.07f));
            }
        }
        // Casing around the opening, on the side of the room; the leaf slides on the other side of the wall.
        const bool  up   = middle > 0.0f || !x;  // the main door: the inside is towards +x
        const float wall = up ? c1 : c0, inner = wall + (up ? 0.2f : -0.2f), out = inner + (up ? 0.03f : -0.03f);
        const float o0 = a0 + 0.1f, o1 = a1 - 0.1f, y1 = hi.y - lo.y;
        const auto trim = [&](float a, float b, float y0, float y, float c, float d) { box(casing, a, b, y0, y, std::min(c, d), std::max(c, d)); };
        trim(o0 - 0.10f, o0, 0.0f, y1, inner, out);
        trim(o1, o1 + 0.10f, 0.0f, y1, inner, out);
        trim(o0, o0 + 0.02f, 0.0f, y1, wall, out);
        trim(o1 - 0.02f, o1, 0.0f, y1, wall, out);
        trim(o0, o1, y1 - 0.04f, y1, wall, out);
    }
};

bool isWall(Part part) { return part == Part::OuterWall || part == Part::InnerWall || part == Part::Roof || part == Part::Slab; }

} // namespace

BuildingScene::BuildingScene()  = default;
BuildingScene::~BuildingScene() = default;

bool BuildingScene::Setup() {
    SetSceneName("Smoke: building (GPU)");
    SetClearColor({0.45f, 0.65f, 0.88f, 1.0f});
    SetSkyboxVisible(false);

    m_solver = std::make_unique<smoke::SmokeSolver>(smokeviz::VisualizationSolverConfig(buildingGrid(kCells[m_resolution])));
    buildingParams(m_building, m_solver->gridSize(), m_solver->params());
    m_state.showOutline = false;
    // The look of the house's smoke (D22); the box is longer, so more samples per ray: one per cell along x.
    m_view.smokeColor     = {0.10f, 0.10f, 0.11f};  // soot: it must stand out behind the pale transparent walls
    m_view.absorption     = 6.0f;
    m_view.ambient        = 0.15f;
    m_view.lightIntensity = 1.0f;
    m_view.shadowStrength = 1.6f;
    m_view.lightSteps     = 8;
    m_view.steps          = 240;

    const std::string shaders = SMOKE_SHADER_DIR;
    if (!m_volumePass.Init(shaders) || !m_outline.Init(shaders)) return false;
    m_overlayShader = std::make_unique<ShaderProgram>(shaders + "/overlay_mesh.vert", shaders + "/obstacle_mesh.frag");
    m_meshShader    = AssetImporter::LoadShader("assets/shaders/mesh.vert", "assets/shaders/mesh.frag");
    if (!m_overlayShader->IsValid() || !m_meshShader || !m_meshShader->IsValid()) return false;
    LoadMeshes();

    SetAmbientLight({0.55f, 0.57f, 0.60f}, 0.6f);
    auto& lights = GetLights();
    lights.Clear();
    lights.SetDirectionalLight(DirectionalLightBuilder().Direction(m_lightDirection).Color(m_lightColor).Intensity(1.6f)
                                   .CastShadow(false).Name("BuildingSun").Build());
    PointLight fire;  // follows the first source (OnUpdate)
    fire.color     = {1.0f, 0.45f, 0.12f};
    fire.radius    = 7.0f;
    fire.name      = "BuildingFire";
    lights.AddPointLight(fire);

    PlaceDefaultLayout();
    SetView(0);
    ReadDemoSettings();
    SyncSolverParams();
    UpdateObstacles();
    const smoke::GridSize g = m_solver->gridSize();
    spdlog::info("[BuildingScene] grid {}x{}x{}, {} solid cells, obstacles in {:.1f} ms", g.nx, g.ny, g.nz,
                 m_rest.count(smoke::CellType::Solid), m_obstacleMs);
    return true;
}

// Unattended checks (with SMOKE_SCENE_SHOT_*, main.cpp):
//   SMOKE_BUILDING_VIEW=<key in Places()>, e.g. office   SMOKE_BUILDING_SOLID=1  opaque walls
//   SMOKE_BUILDING_DOOR=N   at frame N the fire door closes    SMOKE_BUILDING_LOG=1  smoke per zone every 100 frames
//   SMOKE_BUILDING_SOURCES=0   every source off: an empty building
//   SMOKE_BUILDING_DRAW_ALWAYS=1   the smoke is drawn even when there is none, to compare pictures and times
//   SMOKE_BUILDING_FANS=0   every fan off                      SMOKE_BUILDING_SELECT=n  object n is selected
//   SMOKE_BUILDING_CLOSED=1  every door closed from the start  SMOKE_BUILDING_LEAK=cm   gap around closed doors, 0 = tight
//   SMOKE_BUILDING_FAN=x,y,z,yaw,pitch,speed   the first fan   SMOKE_BUILDING_AIR=N   at frame N the room is aired
//   SMOKE_BUILDING_MEASURE=1  window densities are measured    SMOKE_BUILDING_PANEL=tab the panel is open, e.g. Izvori
//   SMOKE_BUILDING_DRAG=frame,object,pixels   from that frame object n is dragged to the right, through the same code
//                                             as the mouse
//   SMOKE_BUILDING_FINE=1   the 0.067 m grid
//   SMOKE_BUILDING_DUCT=1   the ventilation ducts exist from the start, air goes round; 2 = smoke out, fresh air in
//   SMOKE_BUILDING_DEMO=1   the demonstration of the ducts runs from the start (tab Ventilacija)
//   SMOKE_BUILDING_EDIT=1   adds, changes and removes objects of every kind and reports whether the solver followed
void BuildingScene::ReadDemoSettings() {
    if (const char* v = std::getenv("SMOKE_BUILDING_VIEW")) {
        const std::string view = v;
        for (std::size_t n = 0; n < Places().size(); ++n)
            if (view == Places()[n].key) SetView(static_cast<int>(n));
    }
    m_demoFine = std::getenv("SMOKE_BUILDING_FINE") != nullptr;
    if (std::getenv("SMOKE_BUILDING_SOLID")) SetWallsTransparent(false);
    if (const char* fans = std::getenv("SMOKE_BUILDING_FANS"); fans && std::atoi(fans) == 0)
        for (auto& o : m_objects) o->fan.enabled = false;
    if (const char* sources = std::getenv("SMOKE_BUILDING_SOURCES"); sources && std::atoi(sources) == 0)
        for (auto& o : m_objects) o->source.enabled = false;
    m_drawAlways = std::getenv("SMOKE_BUILDING_DRAW_ALWAYS") != nullptr;
    if (const char* fan = std::getenv("SMOKE_BUILDING_FAN"))
        for (auto& o : m_objects)
            if (o->Kind() == Kind::Fan) {
                std::sscanf(fan, "%f,%f,%f,%f,%f,%f", &o->position.x, &o->position.y, &o->position.z, &o->yawDegrees, &o->pitchDegrees, &o->fan.speed);
                SyncRenderItem(*o);
                break;
            }
    if (const char* n = std::getenv("SMOKE_BUILDING_SELECT"))
        m_selected = std::clamp(std::atoi(n), -1, static_cast<int>(m_objects.size()) - 1);
    if (const char* drag = std::getenv("SMOKE_BUILDING_DRAG")) std::sscanf(drag, "%d,%d,%f", &m_demoDrag, &m_demoObject, &m_demoPixels);
    m_measureWindow = std::getenv("SMOKE_BUILDING_MEASURE") != nullptr;
    if (const char* tab = std::getenv("SMOKE_BUILDING_PANEL")) m_forcedTab = tab;
    if (const char* duct = std::getenv("SMOKE_BUILDING_DUCT"); duct && std::atoi(duct) > 0) {
        m_building.ventilation.on = true;
        m_building.ventilation.setExhaust(std::atoi(duct) == 2);
        m_fixedDirty              = true;
        RebuildDucts();
    }
    m_startDemo = std::getenv("SMOKE_BUILDING_DEMO") != nullptr;
    if (std::getenv("SMOKE_BUILDING_EDIT")) CheckEditing();
    if (std::getenv("SMOKE_BUILDING_CLOSED"))
        for (DoorState& door : m_doorStates) door.open = door.goal = 0.0f;
    if (const char* leak = std::getenv("SMOKE_BUILDING_LEAK")) {
        m_doorGap   = static_cast<float>(std::atof(leak));
        m_doorsLeak = m_doorGap > 0.0f;
    }
    if (const char* n = std::getenv("SMOKE_BUILDING_AIR")) m_demoAir = std::max(1, std::atoi(n));
    if (const char* n = std::getenv("SMOKE_BUILDING_DOOR")) m_demoDoor = std::max(1, std::atoi(n));
    m_fixedStep = std::getenv("SMOKE_SCENE_SHOT_FILE") != nullptr;
    // Another time step for the pictures, in seconds: does the smoke depend on it (GPU-008)?
    if (const char* dt = std::getenv("SMOKE_BUILDING_DT")) m_demoDt = std::clamp(static_cast<float>(std::atof(dt)), 0.001f, 1.0f / 15.0f);
    m_logZones = std::getenv("SMOKE_BUILDING_LOG") != nullptr;
}

void BuildingScene::LoadMeshes() {
    m_baseMaterial = std::make_shared<Material>(m_meshShader);
    m_baseMaterial->SetVec4("u_TintColor", {1.0f, 1.0f, 1.0f, 1.0f});
    m_baseMaterial->SetFloat("u_AoStrength", 1.0f);
    const auto makeMaterial = [&](const char* name, const glm::vec3& colour) {
        auto material = std::make_unique<MaterialInstance>(m_baseMaterial);
        material->SetName(name);
        material->SetVec3("u_AlbedoColor", colour);
        material->SetFloat("u_MetallicValue", 0.0f);
        material->SetFloat("u_RoughnessValue", 0.8f);
        material->SetVec3("u_EmissiveColor", glm::vec3(0.0f));
        material->SetFloat("u_EmissiveStrength", 1.0f);
        return material;
    };
    // The models of the house in its colours (HouseScene::LoadHouse).
    const std::pair<const char*, glm::vec3> models[] = {
        {"table.obj", {0.72f, 0.52f, 0.30f}},    {"chair.obj", {0.72f, 0.52f, 0.30f}}, {"sofa.obj", {0.20f, 0.32f, 0.55f}},
        {"bed.obj", {0.80f, 0.80f, 0.85f}},      {"wardrobe.obj", {0.32f, 0.20f, 0.12f}},
        {"shelf.obj", {0.50f, 0.33f, 0.18f}},    {"kitchen_counter.obj", {0.90f, 0.90f, 0.88f}},
        {"fan.obj", {0.20f, 0.30f, 0.42f}}};
    for (const auto& [file, colour] : models) m_modelMaterials.emplace_back(file, makeMaterial(file, colour));
    m_otherMaterial = makeMaterial("mat_building_other", {0.45f, 0.30f, 0.18f});
    const auto add = [&](PartMesh& part, const Mesh* mesh, const char* name, const glm::vec3& colour) {
        part.colour   = colour;
        part.material = makeMaterial(name, colour);
        RenderItem item;
        item.meshMulti           = mesh;
        item.material            = part.material.get();
        item.flags.castShadow    = false;
        item.flags.receiveShadow = false;
        part.item                = AddObject(item);
    };
    const std::map<Part, glm::vec3> colours = {
        {Part::Floor, {0.50f, 0.36f, 0.24f}},     {Part::Slab, {0.60f, 0.46f, 0.32f}},
        {Part::Stairs, {0.62f, 0.62f, 0.66f}},    {Part::OuterWall, {0.84f, 0.76f, 0.64f}},
        {Part::InnerWall, {0.66f, 0.74f, 0.70f}}, {Part::Roof, {0.60f, 0.28f, 0.22f}},
        {Part::Rail, {0.25f, 0.25f, 0.28f}}};
    // Per storey (2 = the roof), so that a view from above can leave out what is higher. The slab belongs to the upper floor.
    std::map<std::pair<Part, int>, Soup> soups;
    for (const Block& b : buildingBlocks())
        if (!isFurniture(b.part))  // furniture: PlaceDefaultLayout
            soups[{b.part, b.part == Part::Roof ? 2 : b.lo.y > kStorey - 0.3f ? 1 : 0}].Add(b.lo, b.hi);
    for (const auto& [key, soup] : soups) {
        PartMesh& target = m_parts[key];
        target.mesh      = soup.Build("BuildingPart");
        add(target, target.mesh.get(), "mat_building_part", colours.at(key.first));
    }
    Soup ground, glass[2];
    ground.Add({-45.0f, -0.35f, -45.0f}, {45.0f, -0.15f, 45.0f});
    m_ground.mesh = ground.Build("BuildingGround");
    add(m_ground, m_ground.mesh.get(), "mat_building_ground", {0.30f, 0.52f, 0.22f});
    m_doorStates.resize(buildingDoors().size());
    m_doors.resize(buildingDoors().size());
    for (std::size_t n = 0; n < m_doors.size(); ++n) {
        const Door& door = buildingDoors()[n];
        DoorLook    look;
        look.Build(door);
        const std::tuple<Soup*, glm::vec3> pieces[] = {
            {&look.frame, door.fireDoor ? glm::vec3(0.72f, 0.14f, 0.10f) : glm::vec3(0.42f, 0.26f, 0.13f)},
            {&look.panels, door.fireDoor ? glm::vec3(0.86f, 0.32f, 0.26f) : glm::vec3(0.62f, 0.42f, 0.24f)},
            {&look.metal, {0.80f, 0.80f, 0.82f}},
            {&look.casing, {0.94f, 0.93f, 0.89f}}};
        for (std::size_t p = 0; p < std::size(pieces); ++p) {
            PartMesh& piece = m_doors[n][p];
            piece.mesh = std::get<0>(pieces[p])->Build("BuildingDoor");
            add(piece, piece.mesh.get(), "mat_building_door", std::get<1>(pieces[p]));
        }
    }

    for (const Window& w : buildingWindows()) {
        Vec3 lo = w.lo, hi = w.hi;  // a thin pane in the middle of the wall
        float& a = hi.x - lo.x < hi.z - lo.z ? lo.x : lo.z;
        float& b = hi.x - lo.x < hi.z - lo.z ? hi.x : hi.z;
        const float middle = 0.5f * (a + b);
        a = middle - 0.01f;
        b = middle + 0.01f;
        glass[w.storey].Add(lo, hi);
    }
    for (int s = 0; s < 2; ++s) m_glass[s] = glass[s].Build("BuildingGlass");
    Soup blades, housing, open, closed;
    blades.Add({-0.04f, -0.24f, -0.05f}, {0.04f, 0.24f, 0.05f});
    blades.Add({-0.04f, -0.05f, -0.24f}, {0.04f, 0.05f, 0.24f});
    housing.Add({-0.35f, -0.30f, -0.30f}, {0.35f, -0.27f, 0.30f});  // 0.7 m long, as the real one
    housing.Add({-0.35f, 0.27f, -0.30f}, {0.35f, 0.30f, 0.30f});
    housing.Add({-0.35f, -0.27f, -0.30f}, {0.35f, 0.27f, -0.27f});
    housing.Add({-0.35f, -0.27f, 0.27f}, {0.35f, 0.27f, 0.30f});
    for (const Duct& d : buildingDucts()) {
        const float x = 0.5f * (kDamperFrom + kDamperTo), y = 0.5f * (d.lo.y + d.hi.y);
        open.Add({x - 0.28f, y - 0.02f, d.lo.z + 0.02f}, {x + 0.28f, y + 0.02f, d.hi.z - 0.02f});  // the blade lies along the air
        closed.Add({kDamperFrom - 0.02f, d.lo.y + 0.01f, d.lo.z + 0.01f}, {kDamperTo + 0.14f, d.hi.y - 0.01f, d.hi.z - 0.01f});  // thicker than the wall, or the wall would hide it
    }
    m_ductBlades    = blades.Build("BuildingDuctBlades");
    m_ductHousing   = housing.Build("BuildingDuctHousing");
    m_dampersOpen   = open.Build("BuildingDampersOpen");
    m_dampersClosed = closed.Build("BuildingDampersClosed");
    m_ductBars.mesh = ground.Build("BuildingGrilles");  // replaced by RebuildDucts
    add(m_ductBars, m_ductBars.mesh.get(), "mat_building_grille", {0.72f, 0.74f, 0.77f});
    RebuildDucts();
}

void BuildingScene::RebuildDucts() {
    const Ventilation& v = m_building.ventilation;
    Soup bars;
    bool any = false;
    const auto grille = [&](const auto& d, float a, float b) {  // in the bottom of the duct: the frame, then the bars across it
        const float y0 = d.lo.y - kDuctWall - 0.03f, y1 = d.lo.y - kDuctWall + 0.02f, rim = 0.05f;
        any = true;
        bars.Add({a - rim, y0, d.lo.z - rim}, {b + rim, y1, d.lo.z});
        bars.Add({a - rim, y0, d.hi.z}, {b + rim, y1, d.hi.z + rim});
        bars.Add({a - rim, y0, d.lo.z}, {a, y1, d.hi.z});
        bars.Add({b, y0, d.lo.z}, {b + rim, y1, d.hi.z});
        for (float x = a + 0.1f; x < b - 0.05f; x += 0.1f) bars.Add({x - 0.01f, y0, d.lo.z}, {x + 0.01f, y1, d.hi.z});
    };
    const auto louvre = [&](const auto& d, float x0, float x1) {  // across an end of the duct
        const float rim = 0.06f;
        any = true;
        bars.Add({x0, d.lo.y - rim, d.lo.z - rim}, {x1, d.lo.y, d.hi.z + rim});
        bars.Add({x0, d.hi.y - 0.02f, d.lo.z - rim}, {x1, d.hi.y, d.hi.z + rim});
        bars.Add({x0, d.lo.y, d.lo.z - rim}, {x1, d.hi.y, d.lo.z});
        bars.Add({x0, d.lo.y, d.hi.z}, {x1, d.hi.y, d.hi.z + rim});
        for (float y = d.lo.y + 0.1f; y < d.hi.y - 0.05f; y += 0.1f) bars.Add({x0, y - 0.015f, d.lo.z}, {x1, y + 0.015f, d.hi.z});
    };
    for (std::size_t n = 0; n < buildingDucts().size(); ++n) {
        const Duct& d = buildingDucts()[n];
        Soup metal;
        for (const Block& b : buildingDuctBlocks(v, n)) metal.Add(b.lo, b.hi);
        m_ducts[n] = metal.Build("BuildingDuct");
        for (std::size_t g = 0; v.on && g < d.grilles.size(); ++g)
            if (v.open[n][g] && !d.grilles[g].atEnd) grille(d, d.grilles[g].from, d.grilles[g].to);
        if (!v.on) continue;
        louvre(d, d.hi.x, d.hi.x + 0.05f);  // on the outer face of the wall
        if (d.grilles[0].atEnd && v.open[n][0]) louvre(d, d.grilles[0].from - 0.05f, d.grilles[0].from);
    }
    if (any) {
        m_ductBars.mesh = bars.Build("BuildingGrilles");
        GetObject(m_ductBars.item).meshMulti = m_ductBars.mesh.get();
    }
    GetObject(m_ductBars.item).flags.visible = any;
}

// The rooms of scenes/Building.cpp with the furniture models of the house. Everything stands right at the walls: a gap
// one cell wide behind it is too narrow for the grid.
void BuildingScene::PlaceDefaultLayout() {
    const std::string house = std::string(SMOKE_ASSET_DIR) + "/house/";
    struct Piece {
        const char *file, *name;
        glm::vec3   position;
        float       yaw;
    };
    const float u = kStorey;
    const Piece pieces[] = {
        // Ground floor: the burning kitchen, living room, store; laundry, workshop.
        {"kitchen_counter.obj", "Kuhinjski element", {-10.47f, 0.0f, -7.0f}, 90.0f},
        {"kitchen_counter.obj", "Kuhinjski element", {-10.47f, 0.0f, -4.4f}, 90.0f},
        {"table.obj", "Stol", {-5.8f, 0.0f, -5.4f}, 90.0f},
        {"chair.obj", "Stolica", {-5.1f, 0.0f, -5.4f}, 90.0f},
        {"sofa.obj", "Kauc", {0.0f, 0.0f, -7.95f}, 180.0f},
        {"table.obj", "Stol", {0.0f, 0.0f, -5.8f}, 0.0f},
        {"wardrobe.obj", "Ormar", {-3.2f, 0.0f, -3.8f}, 90.0f},
        {"shelf.obj", "Polica", {10.63f, 0.0f, -6.0f}, 90.0f},
        {"shelf.obj", "Polica", {10.63f, 0.0f, -5.0f}, 90.0f},
        {"shelf.obj", "Polica", {3.87f, 0.0f, -6.0f}, -90.0f},
        {"kitchen_counter.obj", "Kuhinjski element", {-9.57f, 0.0f, 8.07f}, 180.0f},
        {"table.obj", "Radni stol", {7.0f, 0.0f, 5.0f}, 0.0f},
        {"shelf.obj", "Polica", {10.63f, 0.0f, 4.5f}, 90.0f},
        // Upper floor: three bedrooms, a bedroom and an office.
        {"bed.obj", "Krevet", {-7.2f, u, -7.4f}, 0.0f},
        {"wardrobe.obj", "Ormar", {-10.5f, u, -3.0f}, 90.0f},
        {"bed.obj", "Krevet", {0.0f, u, -7.4f}, 0.0f},
        {"wardrobe.obj", "Ormar", {3.2f, u, -3.6f}, 90.0f},
        {"bed.obj", "Krevet", {7.2f, u, -7.4f}, 0.0f},
        {"wardrobe.obj", "Ormar", {10.5f, u, -3.0f}, 90.0f},
        {"bed.obj", "Krevet", {-7.2f, u, 7.4f}, 180.0f},
        {"table.obj", "Radni stol", {6.3f, u, 5.4f}, 0.0f},
        {"chair.obj", "Stolica", {6.3f, u, 4.6f}, 180.0f},
        {"shelf.obj", "Polica", {3.87f, u, 4.0f}, -90.0f},
    };
    for (const Piece& p : pieces)
        if (Object* o = AddObjectOfKind(Kind::Furniture, house + p.file, p.name, p.position)) {
            o->yawDegrees = p.yaw;
            o->position   = p.position;
            SyncRenderItem(*o);
        }
    constexpr const char* names[] = {"Kuhinja", "Ostava", "Ured (sprat)"};
    for (std::size_t n = 0; n < buildingSources().size(); ++n) {
        const SourcePlace& from = buildingSources()[n];
        if (Object* o = AddObjectOfKind(Kind::Source, house + "source_marker.obj", names[n], vec(from.centre))) {
            // Not the heat of scenes/Building.cpp (up to 40/s, kept for the measuring programs): with it buoyancy beats
            // every fan. The heat of the CPU house, 10/s, is the default of SourceSettings.
            o->source.radius          = from.radius;
            o->source.densityRate     = from.density;
            o->source.softEdge        = kSourceSoftEdge;
            o->source.enabled         = m_building.sources[n];
            SyncRenderItem(*o);
        }
    }
    for (const FanPlace& from : buildingFans())
        if (Object* o = AddObjectOfKind(Kind::Fan, house + "fan.obj", "Ventilator", vec(from.face) - kFanFace)) {
            o->fan.reach = from.reach;
            // The first one stands behind the fire and blows at the door of the kitchen: measured (400 steps), it brings
            // the smoke into the corridor and upstairs sooner. In the corridor (scenes/Building.cpp, kept for the
            // measuring programs) its jet passes under the smoke, which is at the ceiling, and changes almost nothing.
            if (CountKind(Kind::Fan) == 1) {
                o->position     = {-9.4f, 0.0f, -7.6f};
                o->yawDegrees   = -69.0f;
                o->pitchDegrees = 10.0f;
                SyncRenderItem(*o);
            }
        }
    m_selected = -1;
}

// What is drawn: nothing above the storey of a view from above, and no opaque walls when they are transparent.
void BuildingScene::UpdateVisible() {
    for (auto& [key, mesh] : m_parts)
        GetObject(mesh.item).flags.visible = key.second <= m_topStorey && !(m_wallsTransparent && isWall(key.first));
    for (std::size_t n = 0; n < m_doors.size(); ++n)
        for (const PartMesh& piece : m_doors[n]) GetObject(piece.item).flags.visible = buildingDoors()[n].storey <= m_topStorey;
    for (auto& object : m_objects) SyncRenderItem(*object);
}

// Every room of both storeys, from the corner beside its door (D33). The first place is the whole building from outside.
const std::vector<BuildingScene::Place>& BuildingScene::Places() {
    constexpr float eye = 1.7f, up = kStorey + eye;
    static const std::vector<Place> places = {
        {"Izvana", "outside", -1, {-11.0f, 14.0f, -24.0f}, 66.0f, -28.0f},
        {"Odozgo", "top0", 0, {0.0f, 27.0f, -0.6f}, 90.0f, -88.5f},
        {"Hodnik", "corridor", 0, {-10.4f, 1.6f, 0.0f}, 0.0f, -4.0f},
        {"Kuhinja", "fire", 0, {-4.2f, eye, -2.0f}, 218.0f, -10.0f},
        {"Dnevna", "living", 0, {3.1f, eye, -1.9f}, 228.0f, -12.0f},
        {"Ostava", "store", 0, {4.1f, eye, -1.9f}, 317.0f, -12.0f},
        {"Veseraj", "laundry", 0, {-4.1f, eye, 1.9f}, 137.0f, -12.0f},
        {"Radionica", "workshop", 0, {4.1f, eye, 1.9f}, 43.0f, -12.0f},
        {"Stepeniste", "stairs-down", 0, {-3.0f, eye, 1.9f}, 48.0f, 4.0f},
        {"Odozgo", "top1", 1, {0.0f, 30.0f, -0.7f}, 90.0f, -88.5f},
        {"Hodnik", "corridor-up", 1, {-10.4f, kStorey + 1.6f, 0.0f}, 0.0f, -4.0f},
        {"Spavaca 1", "bedroom1", 1, {-4.1f, up, -1.9f}, 223.0f, -14.0f},
        {"Spavaca 2", "bedroom2", 1, {-3.1f, up, -1.9f}, 312.0f, -14.0f},
        {"Spavaca 3", "bedroom3", 1, {4.1f, up, -1.9f}, 317.0f, -14.0f},
        {"Spavaca 4", "bedroom4", 1, {-4.1f, up, 1.9f}, 137.0f, -14.0f},
        {"Ured", "office", 1, {4.1f, up, 1.9f}, 43.0f, -14.0f},
        {"Stepeniste", "stairs", 1, {-2.9f, 4.9f, 1.9f}, 52.0f, -28.0f},
        {"Izlaz kanala", "vent", 0, {16.5f, 3.4f, -11.0f}, 140.0f, -7.0f},
    };
    return places;
}

void BuildingScene::SetView(int place) {
    const int count = static_cast<int>(Places().size());
    m_place         = (place % count + count) % count;
    const Place& p  = Places()[static_cast<std::size_t>(m_place)];
    Camera camera(CameraMode::FreeFly);
    camera.SetPosition(p.eye);
    camera.SetOrientation(p.yaw, p.pitch);
    const bool above = p.storey >= 0 && p.eye.y > 2.0f * kStorey;
    camera.SetFOV(p.storey < 0 || above ? 50.0f : 75.0f);
    camera.SetClipPlanes(0.05f, 200.0f);
    SetCamera(camera);
    m_cameraFreeFlySpeed = 4.0f;
    m_cameraAnchor       = camera.GetPosition();
    m_topStorey          = above ? p.storey : 2;
    SetWallsTransparent(p.storey < 0);
    if (p.storey >= 0) m_newStorey = p.storey;
}

void BuildingScene::SetWallsTransparent(bool transparent) {
    m_wallsTransparent = transparent;
    UpdateVisible();
}

// Beside the chosen window, outside, so that the plume is seen from the side (D25).
void BuildingScene::SetWindowView() {
    const Window&   w      = buildingWindows()[static_cast<std::size_t>(m_window)];
    const glm::vec3 centre = 0.5f * (vec(w.lo) + vec(w.hi)), size = vec(w.hi) - vec(w.lo);
    const int       across = size.x < size.z ? 0 : 2;
    glm::vec3       eye    = centre;
    eye[across] += centre[across] < 0.0f ? -2.5f : 2.5f;
    eye[2 - across] += 3.0f;
    eye.y += 0.4f;
    SetView(0);
    const glm::vec3 look   = centre - eye;
    Camera          camera = GetCamera();
    camera.SetPosition(eye);
    camera.SetOrientation(glm::degrees(std::atan2(look.z, look.x)), -5.0f);
    camera.SetFOV(75.0f);
    SetCamera(camera);
    m_cameraAnchor = eye;
    SetWallsTransparent(false);
}

float BuildingScene::CellSize() const { return kBuildingBoxSize.x / static_cast<float>(m_solver->gridSize().nx); }

// The user's settings stay; only the buoyancy, in cells/s^2, follows the cell size (buildingParams).
void BuildingScene::ApplyResolution(int choice) {
    const float before = CellSize();
    m_resolution = std::clamp(choice, 0, 1);
    m_solver->resize(buildingGrid(kCells[m_resolution]));
    smoke::gpuSceneSettings().pressure.cycles = buildingCycles(m_solver->gridSize());
    spdlog::info("[BuildingScene] cells of {:.3f} m, {} multigrid cycles per step", CellSize(), smoke::gpuSceneSettings().pressure.cycles);
    m_solver->params().buoyancyBeta *= before / CellSize();
    m_smokePossible = false;  // the new fields are empty
    for (auto& o : m_objects) o->source.Restart();
    m_reading = m_readingPeak = {};
    m_fixedDirty = true;
    UpdateObstacles();
}

void BuildingScene::Reset() {
    m_solver->reset();
    m_smokePossible = false;
    for (auto& o : m_objects) o->source.Restart();
    m_reading = m_readingPeak = {};
    m_fuseCelsius.clear();
    m_ductFlows.clear();
    if (m_building.ventilation.tripped) {  // a new start: the dampers are open again
        m_building.ventilation.tripped = false;
        m_fixedDirty = true;
        RebuildDucts();
    }
}

void BuildingScene::Step() {
    // m_inMotion: one more update after everything has stopped takes the velocity away.
    if (m_fixedDirty || m_restDirty || m_inMotion || m_moving >= 0 || DoorsWaiting()) UpdateObstacles();
    SyncSolverParams();
    m_smokePossible = m_smokePossible || AnySourceEmitting();
    smoke::gpuSceneSettings().gap = {0.01f * m_doorGap / CellSize(), kDoorMiddle / CellSize(), (kStorey + kDoorMiddle) / CellSize()};
    smoke::gpuSceneSettings().fanJet = {.seenFromMiddle = true, .rimBoost = m_rimBoost};
    smoke::gpuSceneSettings().cornersByAxis = m_building.ventilation.on;  // the sharp edges of the ducts
    smoke::gpuSceneSettings().ducts = buildingDuctAir(m_building.ventilation, m_solver->gridSize());
    smoke::gpuSceneSettings().probes = buildingFuses(m_building.ventilation, m_solver->gridSize());
    m_solver->step();
    m_ductFlows   = smoke::gpuSceneSettings().ductFlows;
    m_ductFanAngle = std::fmod(m_ductFanAngle + 9.0f * m_solver->params().dt, 6.2831853f);  // chosen by eye, a real fan is a blur
    m_fuseCelsius = smoke::gpuSceneSettings().probeValues;
    for (float& t : m_fuseCelsius) t = buildingCelsius(t, m_solver->params(), m_solver->gridSize());
    if (updateBuildingDampers(m_building.ventilation, m_fuseCelsius)) {
        spdlog::info("[BuildingScene] step {}: the dampers have closed, fusible links at {:.0f} and {:.0f} C", m_solver->stepCount(), m_fuseCelsius[0], m_fuseCelsius[1]);
        m_fixedDirty = true;
        RebuildDucts();
    }
    for (auto& o : m_objects)
        if (o->Kind() == Kind::Source) o->source.Advance(m_solver->params().dt);
    if (m_measureWindow && m_solver->stepCount() % 10 == 0) MeasureWindow();
    AdvanceDuctDemo();
}

// D43, step 4 of the ventilation: the kitchen burns while the air goes round, until a fusible link closes the dampers; then the exhaust.
void BuildingScene::StartDuctDemo() {
    if (m_ductDemo != DuctDemo::Off) StopDuctDemo("");
    const auto fire = std::find_if(m_objects.begin(), m_objects.end(), [](const auto& o) { return o->Kind() == Kind::Source; });
    if (fire == m_objects.end()) {
        m_message = "Demo treba bar jedan izvor.";
        return;
    }
    Reset();
    Ventilation& v = m_building.ventilation;
    v.on = v.fan = true;
    v.damper  = Damper::Automatic;
    v.tripped = false;
    v.setExhaust(false);
    m_building.windowsOpen[0] = false;
    for (DoorState& door : m_doorStates) door.goal = 0.0f;
    m_demoHeat                     = (*fire)->source.temperatureRate;
    (*fire)->source.enabled        = true;
    // As in smoke_gpu_duct, check 7: with the usual heat the fusible link stays near its limit.
    (*fire)->source.temperatureRate = std::max(m_demoHeat, 20.0f);
    m_ductDemo   = DuctDemo::Round;
    m_demoTime   = 0.0f;
    m_message    = "Demo 1/3: vatra, zrak kruzi, dim ide prema ostavi.";
    m_fixedDirty = true;
    RebuildDucts();
}

void BuildingScene::AdvanceDuctDemo() {
    if (m_ductDemo == DuctDemo::Off) return;
    Ventilation& v = m_building.ventilation;
    m_demoTime += m_solver->params().dt;
    const auto next = [&](DuctDemo part, const char* message) {
        spdlog::info("[BuildingScene] demo, step {}: {}", m_solver->stepCount(), message);
        m_ductDemo = part;
        m_demoTime = 0.0f;
        m_message  = message;
    };
    if (m_ductDemo == DuctDemo::Round) {
        if (v.tripped) next(DuctDemo::Closed, "Demo 2/3: osigurac se istopio, zaklopke su zatvorene i ventilator stoji.");
        else if (m_demoTime > 40.0f) StopDuctDemo("Demo prekinut: osigurac nije dosao do granice.");
    } else if (m_ductDemo == DuctDemo::Closed && m_demoTime > 6.0f) {
        v.setExhaust(true);
        v.tripped    = false;
        m_fixedDirty = true;
        RebuildDucts();
        next(DuctDemo::Exhaust, "Demo 3/3: odvod napolje, dim izlazi iz zgrade, svjez zrak ulazi.");
    } else if (m_ductDemo == DuctDemo::Exhaust && m_demoTime > 20.0f) {
        StopDuctDemo("Demo je gotov; odvod i dalje radi.");
    }
}

void BuildingScene::StopDuctDemo(const char* message) {
    m_ductDemo = DuctDemo::Off;
    m_message  = message;
    for (auto& o : m_objects)
        if (o->Kind() == Kind::Source) {
            o->source.temperatureRate = m_demoHeat;
            break;
        }
}

void BuildingScene::AdvanceFrame(float deltaTime) {
    if (m_fixedStep) {
        if (m_demoDt > 0.0f) m_solver->params().dt = m_demoDt;
        return Step();
    }
    // D39: the step is always 1/30 s, because its length changes how much smoke there is (GPU-008). The time that has
    // passed is saved up and spent in whole steps, so a frame may have none. Slow motion takes shorter steps instead,
    // still 30 per second, or the smoke would stand still between them.
    constexpr float kStep = 1.0f / 30.0f;
    m_frameTime += 0.1f * (std::clamp(deltaTime, 0.001f, 0.2f) - m_frameTime);
    const float step      = kStep * std::min(m_timeSpeed, 1.0f);
    m_savedTime          += m_timeSpeed * m_frameTime;
    // At most two steps: when the computer cannot follow, the smoke slows down instead of the picture.
    const int   steps     = std::min(static_cast<int>(m_savedTime / step), 2);
    m_savedTime           = std::min(m_savedTime - static_cast<float>(steps) * step, step);
    m_solver->params().dt = step;
    for (int n = 0; n < steps; ++n) Step();
}

void BuildingScene::OnUpdate(float deltaTime, IInputProvider& input) {
    if (m_screenshotCountdown > 0 && --m_screenshotCountdown == 0) {
        const std::string file = "building_screenshot_" + std::to_string(m_screenshotIndex++) + ".png";
        if (smokeviz::SaveWindowPng(file)) spdlog::info("[BuildingScene] screenshot saved: {}", file);
    }
    glm::vec3 moveDirection{0.0f};
    UpdateStandardCameraAndPlayer(deltaTime, input, m_cameraAnchor, moveDirection, 0.0f);
    ++m_frame;
    if (m_startDemo && m_frame == 2) StartDuctDemo();
    if (m_demoFine && m_frame == 1) ApplyResolution(1);  // not in Setup: the settings of the scene are active only from here on
    if (m_demoDrag > 0) DemoDrag();
    else if (m_demoDt <= 0.0f) HandleMouse(input);  // a measurement must not depend on where the mouse is
    if (input.IsKeyPressed(GLFW_KEY_F12) && m_screenshotCountdown == 0) m_screenshotCountdown = 2;
    if (m_demoAir > 0 && m_frame == m_demoAir) AirRoom();
    if (m_demoDoor > 0 && m_frame == m_demoDoor) m_doorStates[0].goal = 0.0f;
    if (m_state.enabled && !m_state.paused) AdvanceFrame(deltaTime);
    if (m_logZones && m_frame % 100 == 0) LogZones();

    // The light of the fire: the first source.
    PointLight& fire = GetLights().GetPointLights().front();
    fire.intensity   = 0.0f;
    for (const auto& o : m_objects)
        if (o->Kind() == Kind::Source) {
            fire.position  = o->position + glm::vec3(0.0f, 0.6f, 0.0f);
            fire.intensity = o->source.enabled ? 8.0f : 0.0f;
            break;
        }
}

// D25: mean density in half a metre of the room, in the opening and in the open air in front of it.
void BuildingScene::MeasureWindow() {
    const smoke::DensityView v    = m_solver->density();
    const Window&            w    = buildingWindows()[static_cast<std::size_t>(m_window)];
    const glm::vec3          from = vec(w.lo), to = vec(w.hi), origin = vec(kBuildingBoxMin);
    const float              h      = CellSize();
    const int                across = to.x - from.x < to.z - from.z ? 0 : 2;
    const float              side   = from[across] < 0.0f ? -1.0f : 1.0f, face = side < 0.0f ? to[across] : from[across];
    const auto mean = [&](float a, float b) {  // metres outwards from the inner face of the wall
        glm::vec3 lo = from, hi = to;
        lo[across] = face + std::min(side * a, side * b);
        hi[across] = face + std::max(side * a, side * b);
        const int n[3] = {v.nx, v.ny, v.nz};
        int       first[3], last[3];
        for (int c = 0; c < 3; ++c) {
            first[c] = std::max(0, static_cast<int>(std::ceil((lo[c] - origin[c]) / h - 0.5f)));
            last[c]  = std::min(n[c] - 1, static_cast<int>(std::floor((hi[c] - origin[c]) / h - 0.5f)));
        }
        double    sum   = 0.0;
        long long count = 0;
        for (int k = first[2]; k <= last[2]; ++k)
            for (int j = first[1]; j <= last[1]; ++j)
                for (int i = first[0]; i <= last[0]; ++i, ++count) sum += v.origin[i + v.strideJ * j + v.strideK * k];
        return count > 0 ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f;
    };
    m_reading = {mean(-0.5f, 0.0f), mean(0.0f, 0.2f), mean(0.2f, 0.6f)};
    m_readingPeak.inside  = std::max(m_readingPeak.inside, m_reading.inside);
    m_readingPeak.opening = std::max(m_readingPeak.opening, m_reading.opening);
    m_readingPeak.outside = std::max(m_readingPeak.outside, m_reading.outside);
}

void BuildingScene::LogZones() const {
    const smoke::DensityView v = m_solver->density();
    const float h = kBuildingBoxSize.x / static_cast<float>(v.nx);
    double fire = 0.0, corridor = 0.0, ground = 0.0, upper = 0.0, outside = 0.0;
    for (int k = 0; k < v.nz; ++k)
        for (int j = 0; j < v.ny; ++j)
            for (int i = 0; i < v.nx; ++i) {
                const float x = kBuildingBoxMin.x + (static_cast<float>(i) + 0.5f) * h;
                const float y = (static_cast<float>(j) + 0.5f) * h;
                const float z = kBuildingBoxMin.z + (static_cast<float>(k) + 0.5f) * h;
                const bool  in = x > -10.8f && x < 10.8f && z > -8.4f && z < 8.4f;
                double& zone = !in ? outside : y > kStorey ? upper : z > -1.2f && z < 1.2f ? corridor : x < -3.5f && z < 0.0f ? fire : ground;
                zone += v.origin[i + v.strideJ * j + v.strideK * k];
            }
    spdlog::info("[BuildingScene] frame {}, step {}: burning room {:.0f}, corridor {:.0f}, rest of the ground floor {:.0f}, upper floor {:.0f}, outside {:.0f}; "
                 "door {:.2f}, obstacles {:.1f} ms", m_frame, m_solver->stepCount(), fire, corridor, ground, upper, outside, m_doorStates[0].open, m_obstacleMs);
    if (m_measureWindow)
        spdlog::info("[BuildingScene] window {}: room {:.4f}, opening {:.4f}, outside {:.4f}", m_window, m_reading.inside, m_reading.opening, m_reading.outside);
}

void BuildingScene::OnPostRender() {
    if (m_state.enabled && (m_smokePossible || m_drawAlways)) {
        m_densityTexture.Upload(m_solver->density());
        smoke::SmokeDrawing& drawing = smoke::gpuSceneSettings().drawing;
        drawing.clipTop = m_topStorey == 0 ? kStorey - 0.1f : 1.0e9f;  // from above: not the smoke of the upper floor
        m_volumePass.Draw(GetCamera(), m_densityTexture, vec(kBuildingBoxMin), vec(kBuildingBoxSize), m_view,
                          -m_lightDirection, m_lightColor);
    }
    if (m_state.showOutline) m_outline.Draw(GetCamera(), vec(kBuildingBoxMin), vec(kBuildingBoxSize), {0.55f, 0.62f, 0.70f});
    DrawOverlays();
}

// Glass, and the walls when they are transparent: after the smoke, so it stays visible through them.
void BuildingScene::DrawOverlays() {
    if (m_selected >= 0 && !IsHidden(*m_objects[static_cast<std::size_t>(m_selected)])) {
        const Object& o = *m_objects[static_cast<std::size_t>(m_selected)];
        if (o.Kind() == Kind::Source) {
            if (m_showSourceMarker)
                m_outline.DrawSphere(GetCamera(), o.position, o.source.radius, o.source.enabled ? glm::vec3(1.0f, 0.55f, 0.15f) : glm::vec3(0.4f));
        } else {
            glm::vec3 lo, hi;
            o.WorldBounds(lo, hi);
            m_outline.Draw(GetCamera(), lo, hi - lo, {1.0f, 0.85f, 0.2f});
        }
    }
    if (m_showWindowFrame) {
        const Window& w = buildingWindows()[static_cast<std::size_t>(m_window)];
        m_outline.Draw(GetCamera(), vec(w.lo), vec(w.hi) - vec(w.lo), {0.15f, 0.55f, 1.0f});
    }
    const GLboolean hadCull = glIsEnabled(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // premultiplied, like the smoke
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    m_overlayShader->Bind();
    m_overlayShader->SetUniform("u_ViewProj", GetCamera().GetViewProjection());
    m_overlayShader->SetUniform("u_ToLight", glm::normalize(-m_lightDirection));
    m_overlayShader->SetUniform("u_Model", glm::mat4(1.0f));
    const auto draw = [&](const Mesh* mesh, const glm::vec3& colour, float alpha) {
        m_overlayShader->SetUniform("u_Color", colour);
        m_overlayShader->SetUniform("u_Alpha", alpha);
        mesh->DrawAll();
    };
    if (m_wallsTransparent)
        for (const auto& [key, mesh] : m_parts)
            if (isWall(key.first) && key.second <= m_topStorey) draw(mesh.mesh.get(), mesh.colour, key.first == Part::InnerWall ? 0.16f : 0.09f);
    for (std::size_t s = 0; s < 2; ++s)
        if (!m_building.windowsOpen[s] && static_cast<int>(s) <= m_topStorey) draw(m_glass[s].get(), {0.55f, 0.80f, 1.0f}, 0.25f);
    const Ventilation& air = m_building.ventilation;
    if (air.on) {
        // The fans and the dampers before the metal, which is see-through.
        const auto fan = [&](const auto& duct, float from, float to, float direction, bool runs) {
            const glm::vec3 centre{0.5f * (from + to), 0.5f * (duct.lo.y + duct.hi.y), 0.5f * (duct.lo.z + duct.hi.z)};
            const glm::mat4 place = glm::translate(glm::mat4(1.0f), centre);
            m_overlayShader->SetUniform("u_Model", place);
            draw(m_ductHousing.get(), {0.30f, 0.33f, 0.38f}, 0.95f);
            m_overlayShader->SetUniform("u_Model", glm::rotate(place, runs ? direction * m_ductFanAngle : 0.0f, glm::vec3(1.0f, 0.0f, 0.0f)));
            draw(m_ductBlades.get(), runs ? glm::vec3(0.20f, 0.75f, 0.35f) : glm::vec3(0.55f, 0.55f, 0.58f), 0.95f);
        };
        const bool runs = air.fan && !air.dampersClosed();
        fan(buildingDucts()[0], kDuctFanFrom, kDuctFanTo, 1.0f, runs);
        fan(buildingDucts()[1], kFreshFanFrom, kFreshFanTo, -1.0f, runs && air.outside);
        m_overlayShader->SetUniform("u_Model", glm::mat4(1.0f));
        air.dampersClosed() ? draw(m_dampersClosed.get(), {0.90f, 0.15f, 0.10f}, 0.85f) : draw(m_dampersOpen.get(), {0.20f, 0.75f, 0.35f}, 0.85f);
    }
    if (m_building.ventilation.on) {
        draw(m_ducts[0].get(), {0.95f, 0.62f, 0.35f}, 0.22f);  // supply: from the fire
        draw(m_ducts[1].get(), {0.45f, 0.65f, 0.90f}, 0.22f);  // return
    }
    for (int n = 0; n < static_cast<int>(m_objects.size()); ++n) {
        Object& o = *m_objects[static_cast<std::size_t>(n)];
        if (IsHidden(o)) continue;
        if (o.Kind() == Kind::Furniture && o.mode == 2) {  // porous: the smoke stays visible through it
            m_overlayShader->SetUniform("u_Model", o.Model());
            draw(o.RenderMesh(), {0.75f, 0.55f, 0.25f}, 0.45f);
        } else if (o.Kind() == Kind::Fan && o.fan.enabled && (m_showFanReach || n == m_selected)) {
            const glm::vec3 shape{o.fan.radius, o.fan.reach, o.fan.spread};
            if (!o.regionMesh || o.regionShape != shape) {
                o.regionMesh  = BuildFanCone(o.fan);
                o.regionShape = shape;
            }
            Transform jet;
            jet.SetTranslation(o.LocalToWorld(kFanFace));
            jet.SetRotation(o.MakeTransform().GetRotation());
            m_overlayShader->SetUniform("u_Model", jet.GetModelMatrix());
            draw(o.regionMesh.get(), {0.35f, 0.65f, 1.0f}, 0.12f);
        }
    }
    ShaderProgram::Unbind();
    if (!hadCull) glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
}
