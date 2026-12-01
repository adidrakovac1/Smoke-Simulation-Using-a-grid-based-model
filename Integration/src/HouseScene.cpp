#include "smokeviz/HouseScene.h"

#include "smokeviz/MeshBuild.h"
#include "smokeviz/MousePicker.h"
#include "smokeviz/Screenshot.h"
#include "smokeviz/SolverSetup.h"

#include "assets/AssetImporter.h"
#include "core/IInputProvider.h"
#include "core/Material.h"
#include "core/Mesh.h"
#include "core/ShaderProgram.h"
#include "scene/LightBuilder.h"
#include "smoke/SmokeSolver.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace smokeviz {

namespace {

// The inside of the house, in metres (the same numbers as tools/make_house_meshes.py), and the solver box: the
// house plus a strip of open air on the four sides (D23). 1.2 m is a whole number of cells for every cell size.
constexpr glm::vec3 kHouseMin{-6.0f, 0.0f, -4.5f};
constexpr glm::vec3 kHouseSize{12.0f, 3.0f, 9.0f};
constexpr float     kOutside = 1.2f;
constexpr glm::vec3 kBoxMin{kHouseMin.x - kOutside, kHouseMin.y, kHouseMin.z - kOutside};
constexpr glm::vec3 kBoxSize{kHouseSize.x + 2.0f * kOutside, kHouseSize.y, kHouseSize.z + 2.0f * kOutside};
// The smoke fades from kClearAir metres outside the inner face of the outer wall to the edge of the box, so that
// a plume is first seen leaving the window. Both values are chosen visually.
constexpr float kClearAir    = 0.65f;
constexpr float kOutflowRate = 3.0f;
// Middle of every doorway at fan height (tools/make_house_meshes.py, house()).
constexpr glm::vec3 kDoors[] = {{-3.1f, 1.1f, 0.5f}, {3.3f, 1.1f, 0.5f}, {1.0f, 1.1f, -1.8f}};

// D25: the window openings (tools/make_house_meshes.py, house(): sill 0.9, top 2.7, walls 0.25 m thick). `axis` is
// the axis across the wall (0 = x, 2 = z), `side` the outward direction, [a, b] the opening along the wall.
struct Window {
    int   axis;
    float side, a, b;
    glm::vec3 Min() const {
        const float wall = side < 0.0f ? kHouseMin[axis] - kWall : kHouseMin[axis] + kHouseSize[axis];
        return axis == 2 ? glm::vec3(a, kSill, wall) : glm::vec3(wall, kSill, a);
    }
    glm::vec3 Size() const {
        return axis == 2 ? glm::vec3(b - a, kTop - kSill, kWall) : glm::vec3(kWall, kTop - kSill, b - a);
    }
    glm::vec3 Centre() const { return Min() + 0.5f * Size(); }
    static constexpr float kWall = 0.25f, kSill = 0.9f, kTop = 2.7f;
};
// The order of kWindowLabels (HouseSceneUI.cpp): south 1-3, north 1-2, west 1-2, east 1-2.
constexpr Window kWindows[] = {{2, -1.0f, -4.8f, -3.4f}, {2, -1.0f, -1.8f, -0.4f}, {2, -1.0f, 3.0f, 4.6f},
                               {2, 1.0f, -2.2f, -0.8f},  {2, 1.0f, 4.0f, 5.4f},    {0, -1.0f, -2.6f, -1.2f},
                               {0, -1.0f, 1.8f, 3.2f},   {0, 1.0f, -2.6f, -1.2f},  {0, 1.0f, 1.8f, 3.2f}};
constexpr int kWindowCount = static_cast<int>(sizeof(kWindows) / sizeof(kWindows[0]));
// A density below this becomes 0 while the smoke fades (SmokeParams::fadeFloor); chosen, not measured.
constexpr float kFadeFloor = 0.001f;

// 0 living room, 1 kitchen, 2 bedroom, 3 study.
int RoomAt(float x, float z) { return z < 0.5f ? (x < 1.0f ? 0 : 1) : (x < 0.0f ? 2 : 3); }

// Cell sizes offered in the panel (metres). They divide the house exactly, so the cells stay cubes, which the
// solver assumes (h = 1 in cell units, decision D4): 0.10 -> 144 x 30 x 114, 0.075 -> 192 x 40 x 152,
// 0.06 -> 240 x 50 x 190 (the FPS below are from before D23, without the open air). Default: 0.075 (index 1, HouseScene.h). Rough check on PC-2 (2026-11-21, one session,
// 15 rounds, median; docs/plan/ARCHITECTURE.md section 6, D22): a step on 0.075 is 2.7x and on 0.06 5.6x the
// step on 0.10; with 0.075 the app ran at about 68 FPS, 0.06 does not fit into a 60 FPS frame.
constexpr float       kCellSizes[]   = {0.10f, 0.075f, 0.06f};
constexpr int         kCellSizeCount = 3;

// Centre of the fan's face in fan.obj coordinates (tools/make_house_meshes.py, fan()).
constexpr glm::vec3 kFanFaceOffset{0.10f, 1.10f, 0.0f};
// Radius of source_marker.obj (metres); the marker is scaled to the source radius.
constexpr float kMarkerRadius = 0.10f;

const char* ShaderDir() { return SMOKE_SHADER_DIR; }
std::string HouseAsset(const std::string& file) { return std::string(SMOKE_ASSET_DIR) + "/house/" + file; }

smoke::GridSize GridFor(float cell) {
    return {static_cast<int>(std::lround(kBoxSize.x / cell)), static_cast<int>(std::lround(kBoxSize.y / cell)),
            static_cast<int>(std::lround(kBoxSize.z / cell))};
}

} // namespace

HouseScene::HouseScene()  = default;
HouseScene::~HouseScene() = default;

bool HouseScene::Setup() {
    spdlog::info("[HouseScene] Setting up (meshes from {})", HouseAsset(""));
    SetSceneName("Smoke: house");
    SetClearColor({0.45f, 0.65f, 0.88f, 1.0f});  // blue sky behind the windows (the same colour as TerrainScene)
    SetSkyboxVisible(false);

    // One solver box = the inside of the house, D19/D20 settings (smokeviz/SolverSetup.h).
    m_solver = std::make_unique<smoke::SmokeSolver>(VisualizationSolverConfig(GridFor(kCellSizes[m_resolution])));
    const smoke::GridSize g = m_solver->gridSize();
    spdlog::info("[HouseScene] solver: CpuParallel, {} threads, grid {}x{}x{} ({} m cells)", m_solver->threadCount(),
                 g.nx, g.ny, g.nz, kCellSizes[m_resolution]);
    m_state.showOutline = false;
    // Visual defaults for the house, chosen on screenshots (2026-11-21, D22; docs/plan/MATH.md, section 3):
    // darker and denser smoke than in the empty smoke scene (it must stand out in front of the walls), and a
    // stronger buoyancy. The solver works in cell units (D4) and the house is 160 cells long, so with the 64^3
    // buoyancy the smoke needs long to fill it. Everything stays editable in the panel.
    // Light grey smoke with strong self-shadowing: the lit top is bright and the core is darker, so the smoke has
    // structure and stands out both in front of light and of coloured walls. 224 steps: the box is 14.4 m long,
    // 96 steps would sample it every 15 cm, coarser than the 7.5 cm cells.
    m_view.smokeColor     = {0.80f, 0.80f, 0.82f};
    m_view.absorption     = 10.0f;
    m_view.ambient        = 0.30f;
    m_view.lightIntensity = 1.0f;
    m_view.shadowStrength = 1.6f;
    m_view.lightSteps     = 8;
    m_view.steps          = 224;
    // D23: beta 6 -> 30 and dt 1/30 -> 1/15, measured with SMOKE_HOUSE_LOG: at frame 900 about 10x as much smoke
    // has reached the kitchen (394 -> 4118). More pressure iterations (6 -> 40) did not help.
    m_solver->params().buoyancyBeta = 30.0f;
    // dt = 1/15 s instead of 1/60 s: still one step per frame (D17), but each frame advances the simulation four
    // times as far (semi-Lagrangian advection stays stable; MATH.md 4).
    m_solver->params().dt = 1.0f / 15.0f;

    if (!m_volumePass.Init(ShaderDir()) || !m_outline.Init(ShaderDir())) {
        spdlog::error("[HouseScene] smoke shaders failed to load");
        return false;
    }
    m_overlayShader = std::make_unique<ShaderProgram>(std::string(ShaderDir()) + "/overlay_mesh.vert",
                                                      std::string(ShaderDir()) + "/obstacle_mesh.frag");
    if (!m_overlayShader->IsValid()) spdlog::warn("[HouseScene] overlay shader failed; sources and fan reach not drawn");

    if (!LoadHouse()) return false;
    SetupLights();
    SetupCamera(false);
    PlaceDefaultLayout();
    ReadDemoSettings();
    RebuildObstacles();
    return true;
}

// Unattended checks (with SMOKE_SCENE_SHOT_INDEX / _FILE / _FRAMES in main.cpp):
//   SMOKE_HOUSE_VIEW=above   camera above the house, ceiling hidden
//   SMOKE_HOUSE_FAN=1        one fan in the living room, blowing towards the kitchen
//   SMOKE_HOUSE_MOVE=N       from frame N the wardrobe is moved through the smoke of the living room (D23)
//   SMOKE_HOUSE_MOVE_CHAIR=1 a chair instead of the wardrobe
//   SMOKE_HOUSE_NEAR=1       camera close to the default source
//   SMOKE_HOUSE_CLOSED=1     windows closed
//   SMOKE_HOUSE_BETA=X       buoyancy beta;  SMOKE_HOUSE_SOURCE=x,z  place of the first source
//   SMOKE_HOUSE_DT=X         time step in seconds
//   SMOKE_HOUSE_ITER=K       pressure iterations
//   SMOKE_HOUSE_LOG=1        every 100 frames: how much smoke is in every room and outside
//   SMOKE_HOUSE_CELL=0|1|2   cell size (index into kCellSizes)
//   SMOKE_HOUSE_WINDOW=1     an ordinary fan in the living room aimed at the window, camera outside (D25)
//   SMOKE_HOUSE_TIMER=X      the first source emits for X seconds of simulated time
//   SMOKE_HOUSE_SELECT=1     the first source is selected (its marker is drawn)
void HouseScene::ReadDemoSettings() {
    if (const char* cell = std::getenv("SMOKE_HOUSE_CELL")) {
        m_pendingResolution = std::clamp(std::atoi(cell), 0, kCellSizeCount - 1);
        ApplyResolution(m_pendingResolution);
    }
    if (const char* view = std::getenv("SMOKE_HOUSE_VIEW"); view != nullptr && std::string(view) == "above") {
        SetupCamera(true);
        m_showCeiling = false;
        SetHouseItemVisible(m_ceiling.item, false);
    }
    if (std::getenv("SMOKE_HOUSE_FAN") != nullptr)
        AddSceneObject(SceneObjectKind::Fan, HouseAsset("fan.obj"), "Ventilator", {-2.4f, 0.0f, -3.0f});
    if (const char* move = std::getenv("SMOKE_HOUSE_MOVE")) m_demoMove = std::max(1, std::atoi(move));
    if (const char* beta = std::getenv("SMOKE_HOUSE_BETA"))
        m_solver->params().buoyancyBeta = static_cast<float>(std::atof(beta));
    if (const char* k = std::getenv("SMOKE_HOUSE_ITER")) m_solver->params().jacobiIterations = std::atoi(k);
    if (const char* dt = std::getenv("SMOKE_HOUSE_DT")) m_solver->params().dt = static_cast<float>(std::atof(dt));
    if (const char* at = std::getenv("SMOKE_HOUSE_SOURCE")) {  // "x,z" of the first source
        for (auto& object : m_objects)
            if (object->Kind() == SceneObjectKind::Source) {
                std::sscanf(at, "%f,%f", &object->position.x, &object->position.z);
                break;
            }
    }
    m_logRooms = std::getenv("SMOKE_HOUSE_LOG") != nullptr;
    if (std::getenv("SMOKE_HOUSE_NEAR") != nullptr) {
        Camera camera = GetCamera();
        camera.SetPosition({-1.6f, 1.8f, 0.1f});
        camera.SetOrientation(-82.0f, -22.0f);
        SetCamera(camera);
        m_cameraAnchor = camera.GetPosition();
    }
    if (std::getenv("SMOKE_HOUSE_WINDOW") != nullptr) {
        if (SceneObject* fan = AddSceneObject(SceneObjectKind::Fan, HouseAsset("fan.obj"), "Ventilator", {-1.1f, 0.0f, -2.2f}))
            AimFanAtWindow(*fan);
        SetupWindowCamera();
    }
    if (std::getenv("SMOKE_HOUSE_CLOSED") != nullptr) m_windowsOpen = false;
    m_selected = -1;
    for (int i = 0; i < static_cast<int>(m_objects.size()); ++i) {
        SceneObject& object = *m_objects[static_cast<std::size_t>(i)];
        if (object.Kind() != SceneObjectKind::Source) continue;
        if (const char* seconds = std::getenv("SMOKE_HOUSE_TIMER")) {
            object.source.timed    = true;
            object.source.duration = static_cast<float>(std::atof(seconds));
        }
        if (std::getenv("SMOKE_HOUSE_SELECT") != nullptr) m_selected = i;
        break;
    }
}

// ─── Setup ───────────────────────────────────────────────────────────────────

bool HouseScene::LoadHouse() {
    m_meshShader = AssetImporter::LoadShader("assets/shaders/mesh.vert", "assets/shaders/mesh.frag");
    if (!m_meshShader || !m_meshShader->IsValid()) {
        spdlog::error("[HouseScene] mesh shader not found (the working directory must be Renderer/)");
        return false;
    }
    m_baseMaterial = std::make_shared<Material>(m_meshShader);
    m_baseMaterial->SetVec4("u_TintColor", {1.0f, 1.0f, 1.0f, 1.0f});
    m_baseMaterial->SetFloat("u_AoStrength", 1.0f);
    auto makeMaterial = [&](const char* name, glm::vec3 albedo, float roughness, glm::vec3 emissive) {
        auto m = std::make_unique<MaterialInstance>(m_baseMaterial);
        m->SetName(name);
        m->SetVec3("u_AlbedoColor", albedo);
        m->SetFloat("u_MetallicValue", 0.0f);
        m->SetFloat("u_RoughnessValue", roughness);
        m->SetVec3("u_EmissiveColor", emissive);
        m->SetFloat("u_EmissiveStrength", 1.0f);
        return m;
    };
    const glm::vec3 none{0.0f};
    m_outerWallMaterial = makeMaterial("mat_house_outer_wall", {0.86f, 0.78f, 0.64f}, 0.9f, none);  // warm beige
    m_innerWallMaterial = makeMaterial("mat_house_inner_wall", {0.62f, 0.72f, 0.66f}, 0.9f, none);  // sage green
    m_floorMaterial     = makeMaterial("mat_house_floor", {0.55f, 0.36f, 0.20f}, 0.7f, none);       // wooden floor
    m_ceilingMaterial   = makeMaterial("mat_house_ceiling", {0.92f, 0.92f, 0.90f}, 0.9f, none);
    m_groundMaterial    = makeMaterial("mat_house_ground", {0.30f, 0.52f, 0.22f}, 0.95f, none);    // grass
    m_frameMaterial     = makeMaterial("mat_house_frame", {0.95f, 0.95f, 0.95f}, 0.5f, none);
    m_furnitureMaterial = makeMaterial("mat_house_furniture", {0.45f, 0.30f, 0.18f}, 0.6f, none);
    const std::pair<const char*, glm::vec3> modelColours[] = {
        {"table.obj", {0.72f, 0.52f, 0.30f}},    {"chair.obj", {0.72f, 0.52f, 0.30f}},
        {"sofa.obj", {0.20f, 0.32f, 0.55f}},     {"bed.obj", {0.80f, 0.80f, 0.85f}},
        {"wardrobe.obj", {0.32f, 0.20f, 0.12f}}, {"shelf.obj", {0.50f, 0.33f, 0.18f}},
        {"kitchen_counter.obj", {0.90f, 0.90f, 0.88f}}};
    for (const auto& [file, colour] : modelColours)
        m_modelMaterials.emplace_back(file, makeMaterial(file, colour, 0.6f, none));
    m_sourceMaterial    = makeMaterial("mat_house_source", {0.9f, 0.45f, 0.1f}, 0.5f, {0.9f, 0.4f, 0.05f});
    m_fanMaterial       = makeMaterial("mat_house_fan", {0.30f, 0.38f, 0.48f}, 0.4f, {0.0f, 0.0f, 0.0f});

    struct Part {
        SceneObject*      object;
        const char*       file;
        MaterialInstance* material;
    };
    // The glass is loaded like the rest but has no material: it is drawn as a transparent overlay.
    const Part parts[] = {{&m_ground, "house_ground.obj", m_groundMaterial.get()},
                          {&m_floor, "house_floor.obj", m_floorMaterial.get()},
                          {&m_shell, "house_shell.obj", m_outerWallMaterial.get()},
                          {&m_frames, "house_frames.obj", m_frameMaterial.get()},
                          {&m_glass, "house_glass.obj", nullptr},
                          {&m_ceiling, "house_ceiling.obj", m_ceilingMaterial.get()},
                          {&m_innerWalls, "house_inner_walls.obj", m_innerWallMaterial.get()}};
    for (const Part& part : parts) {
        std::string error;
        if (!part.object->Load(HouseAsset(part.file), part.file, SceneObjectKind::Furniture, &error)) {
            spdlog::error("[HouseScene] {}: {} (run tools/make_house_meshes.py)", part.file, error);
            return false;
        }
        if (part.material == nullptr) continue;
        RenderItem item;
        item.meshMulti           = part.object->RenderMesh();
        item.material            = part.material;
        item.flags.castShadow    = false;
        item.flags.receiveShadow = false;
        part.object->item        = static_cast<long long>(AddObject(item));
    }
    return true;
}

void HouseScene::SetupLights() {
    // No shadow maps (smoke is not in the Renderer's shadow pass): a sun that lights every surface by its angle,
    // a bright ambient part, and one point light under the ceiling of each room.
    SetAmbientLight({0.55f, 0.57f, 0.60f}, 0.55f);
    auto& lights = GetLights();
    lights.Clear();
    lights.SetDirectionalLight(DirectionalLightBuilder()
                                   .Direction(m_lightDirection)
                                   .Color(m_lightColor)
                                   .Intensity(1.6f)
                                   .CastShadow(false)
                                   .Name("HouseSun")
                                   .Build());
    const glm::vec3 roomCentres[] = {{-2.5f, 2.7f, -2.0f}, {3.5f, 2.7f, -2.0f}, {-3.0f, 2.7f, 2.5f}, {3.0f, 2.7f, 2.5f}};
    for (const glm::vec3& centre : roomCentres) {
        PointLight light;
        light.position  = centre;
        light.color     = {1.0f, 0.92f, 0.80f};
        light.intensity = 2.0f;
        light.radius    = 6.0f;
        light.name      = "HouseRoomLight";
        lights.AddPointLight(light);
    }
}

void HouseScene::SetupCamera(bool fromAbove) {
    // FreeFly: right mouse button looks around, WASD moves, Space / Ctrl up and down (CameraController.cpp).
    Camera camera(CameraMode::FreeFly);
    if (fromAbove) {
        camera.SetPosition({0.0f, 15.0f, 7.5f});
        camera.SetOrientation(-90.0f, -62.0f);
    } else {
        camera.SetPosition({-5.2f, 1.6f, -4.0f});  // eye height in the corner of the living room
        camera.SetOrientation(35.0f, -12.0f);
    }
    camera.SetFOV(70.0f);
    camera.SetClipPlanes(0.05f, 200.0f);
    SetCamera(camera);
    m_cameraFreeFlySpeed = 2.5f;
    m_cameraAnchor       = camera.GetPosition();
}

void HouseScene::PlaceDefaultLayout() {
    struct Piece {
        const char* file;
        const char* name;
        glm::vec3   position;
        float       yaw;
    };
    // Living room (south-west), kitchen (south-east), bedroom (north-west), study (north-east).
    const Piece pieces[] = {
        {"sofa.obj", "Kauc", {-3.5f, 0.0f, -3.9f}, 180.0f},  {"table.obj", "Stol", {-3.0f, 0.0f, -1.6f}, 0.0f},
        {"chair.obj", "Stolica", {-3.0f, 0.0f, -0.9f}, 0.0f}, {"chair.obj", "Stolica", {-3.0f, 0.0f, -2.3f}, 180.0f},
        {"kitchen_counter.obj", "Kuhinjski element", {4.2f, 0.0f, -4.1f}, 0.0f},
        {"bed.obj", "Krevet", {-3.5f, 0.0f, 3.4f}, 0.0f},     {"wardrobe.obj", "Ormar", {-0.5f, 0.0f, 2.2f}, 90.0f},
        {"shelf.obj", "Polica", {3.0f, 0.0f, 4.2f}, 0.0f},
    };
    for (const Piece& piece : pieces)
        if (SceneObject* object = AddSceneObject(SceneObjectKind::Furniture, HouseAsset(piece.file), piece.name, piece.position)) {
            object->yawDegrees = piece.yaw;
            SyncRenderItem(*object);
        }
    // One smoke source on the floor of the living room, between the table and the kitchen.
    if (SceneObject* source = AddSceneObject(SceneObjectKind::Source, HouseAsset("source_marker.obj"), "Izvor",
                                             {-1.2f, 0.25f, -2.6f}))
        SyncRenderItem(*source);
    m_selected = -1;
}

// ─── Objects ─────────────────────────────────────────────────────────────────

SceneObject* HouseScene::AddSceneObject(SceneObjectKind kind, const std::string& path, const std::string& name,
                                        const glm::vec3& position) {
    if (kind == SceneObjectKind::Source && CountKind(kind) >= kMaxSources) return nullptr;
    if (kind == SceneObjectKind::Fan && CountKind(kind) >= kMaxFans) return nullptr;

    auto        object = std::make_unique<SceneObject>();
    std::string error;
    if (!object->Load(path, name, kind, &error)) {
        m_message = "Greska (" + path + "): " + error;
        spdlog::warn("[HouseScene] {}", m_message);
        return nullptr;
    }
    object->position = position;

    // Sources are drawn as transparent overlays (an opaque marker would hide the smoke it makes), so they get
    // no RenderItem. Furniture and fans are ordinary opaque objects of the Renderer.
    if (kind != SceneObjectKind::Source) {
        RenderItem item;
        item.meshMulti           = object->RenderMesh();
        item.material            = MaterialFor(*object);
        item.flags.castShadow    = false;
        item.flags.receiveShadow = false;
        if (!m_freeItems.empty()) {
            object->item = static_cast<long long>(m_freeItems.back());
            m_freeItems.pop_back();
            GetObject(static_cast<std::size_t>(object->item)) = item;
        } else {
            object->item = static_cast<long long>(AddObject(item));
        }
    }
    ClampToHouse(*object);
    SyncRenderItem(*object);
    m_objects.push_back(std::move(object));
    m_selected       = static_cast<int>(m_objects.size()) - 1;
    m_obstaclesDirty = true;
    return m_objects.back().get();
}

void HouseScene::RemoveSceneObject(int index) {
    if (index < 0 || index >= static_cast<int>(m_objects.size())) return;
    SceneObject& object = *m_objects[static_cast<std::size_t>(index)];
    // The first smoke source stays (it can be switched off instead): the scene always has 1 to 8 sources.
    if (object.Kind() == SceneObjectKind::Source && CountKind(SceneObjectKind::Source) <= 1) {
        m_message = "Prvi izvor se ne uklanja; iskljuci ga ako ne treba.";
        return;
    }
    if (object.item >= 0) {
        // The Scene has no "remove": hide the slot and reuse it for the next object. The slot keeps pointing at
        // a mesh that stays alive (the house shell), never at the mesh that is about to be freed.
        RenderItem& item   = GetObject(static_cast<std::size_t>(object.item));
        item.flags.visible = false;
        item.meshMulti     = m_shell.RenderMesh();
        m_freeItems.push_back(static_cast<std::size_t>(object.item));
    }
    m_objects.erase(m_objects.begin() + index);
    if (m_selected == index) m_selected = -1;
    else if (m_selected > index) --m_selected;
    m_dragging       = false;
    m_moving         = -1;
    m_obstaclesDirty = true;
}

void HouseScene::SyncRenderItem(SceneObject& object) {
    if (object.Kind() == SceneObjectKind::Source) object.scale = std::max(object.source.radius, 0.01f) / kMarkerRadius;
    if (object.item < 0) return;
    RenderItem& item = GetObject(static_cast<std::size_t>(object.item));
    item.transform   = object.MakeTransform();
    item.material    = MaterialFor(object);
    // Porous furniture is drawn as a transparent overlay after the smoke (smoke must stay visible through it).
    item.flags.visible = !(object.Kind() == SceneObjectKind::Furniture && object.mode == 2);
}

void HouseScene::SetHouseItemVisible(long long item, bool visible) {
    if (item >= 0) GetObject(static_cast<std::size_t>(item)).flags.visible = visible;
}

int HouseScene::CountKind(SceneObjectKind kind) const {
    return static_cast<int>(std::count_if(m_objects.begin(), m_objects.end(),
                                          [kind](const auto& o) { return o->Kind() == kind; }));
}

const MaterialInstance* HouseScene::MaterialFor(const SceneObject& object) const {
    switch (object.Kind()) {
        case SceneObjectKind::Fan: return m_fanMaterial.get();
        case SceneObjectKind::Source: return m_sourceMaterial.get();
        default: break;
    }
    const std::string& path = object.Path();
    for (const auto& [file, material] : m_modelMaterials)
        if (path.size() >= file.size() && path.compare(path.size() - file.size(), file.size(), file) == 0)
            return material.get();
    return m_furnitureMaterial.get();
}

// ─── Simulation ──────────────────────────────────────────────────────────────

float HouseScene::CellSize() const { return kBoxSize.x / static_cast<float>(m_solver->gridSize().nx); }

void HouseScene::ApplyResolution(int choice) {
    m_resolution = std::clamp(choice, 0, kCellSizeCount - 1);
    m_moving = -1;  // m_restGrid has the old size
    m_solver->resize(GridFor(kCellSizes[m_resolution]));  // also drops the obstacles: rebuilt below
    RestartTimers();
    m_densityDirty   = true;
    m_obstaclesDirty = true;
    const smoke::GridSize g = m_solver->gridSize();
    spdlog::info("[HouseScene] grid {}x{}x{} ({} m cells)", g.nx, g.ny, g.nz, kCellSizes[m_resolution]);
}

// Walls, closed windows, furniture and solid fans -> one ObstacleGrid (voxelize adds to what the grid already
// holds, Obstacles.h), plus the Outflow cells of the open air (D23).
void HouseScene::BuildObstacleGrid(smoke::ObstacleGrid& grid, int skip) const {
    grid.resize(m_solver->gridSize());
    const smoke::GridSize g = grid.size();
    const float           h = CellSize();
    for (int k = 1; k <= g.nz; ++k)
        for (int i = 1; i <= g.nx; ++i) {
            const float x = kBoxMin.x + (static_cast<float>(i) - 0.5f) * h;
            const float z = kBoxMin.z + (static_cast<float>(k) - 0.5f) * h;
            const float outside = std::max({kHouseMin.x - x, x - (kHouseMin.x + kHouseSize.x), kHouseMin.z - z,
                                            z - (kHouseMin.z + kHouseSize.z)});
            if (outside < kClearAir) continue;
            for (int j = 1; j <= g.ny; ++j) grid.set(i, j, k, smoke::CellType::Outflow);
        }
    grid.outflowRate = kOutflowRate;

    const smoke::VoxelizeOptions solid;
    smoke::voxelize(m_innerWalls.BoxMesh(kBoxMin, kBoxSize), solid, grid);
    smoke::voxelize(m_shell.BoxMesh(kBoxMin, kBoxSize), solid, grid);
    if (!m_windowsOpen) {
        smoke::VoxelizeOptions pane;
        // As thick as the wall (0.25 m): the back-trace of the advection may jump over a pane of two cells.
        pane.shellHalfThickness = std::max(1.0f, 0.125f / CellSize());
        smoke::voxelize(m_glass.BoxMesh(kBoxMin, kBoxSize), pane, grid);
    }
    for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        if (i != skip) VoxelizeObject(*m_objects[static_cast<std::size_t>(i)], false, grid);
    grid.porousDrag          = m_porousDrag;
    grid.porousDensityFilter = m_porousFilter;
}

void HouseScene::VoxelizeObject(const SceneObject& object, bool moving, smoke::ObstacleGrid& grid) const {
    smoke::VoxelizeOptions options;
    options.moving = moving;
    if (object.Kind() == SceneObjectKind::Furniture) {
        options.mode = object.mode == 2   ? smoke::ObstacleMode::Porous
                       : object.mode == 1 ? smoke::ObstacleMode::Shell
                                          : smoke::ObstacleMode::Solid;
        // A shell must be at least two cells thick, or pressure leaks through it (OBSTACLES.md, section 5).
        if (options.mode == smoke::ObstacleMode::Shell) options.shellHalfThickness = 1.0f;
    } else if (!(object.Kind() == SceneObjectKind::Fan && object.fan.solid)) {
        return;  // sources never, fans only when their body is an obstacle
    }
    smoke::voxelize(object.BoxMesh(kBoxMin, kBoxSize), options, grid);
}

void HouseScene::RebuildObstacles() {
    const auto          start = std::chrono::steady_clock::now();
    smoke::ObstacleGrid grid;
    BuildObstacleGrid(grid, -1);
    m_solver->setObstacles(grid);
    m_obstaclesDirty = false;

    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    m_obstacleMessage = "Prepreke: celija cvrstih " + std::to_string(grid.count(smoke::CellType::Solid)) +
                        ", poroznih " + std::to_string(grid.count(smoke::CellType::Porous)) + " (" +
                        std::to_string(static_cast<int>(ms)) + " ms)";
    spdlog::info("[HouseScene] {}", m_obstacleMessage);
}

// D23: from now on the object is a moving obstacle. Everything else is voxelized once and kept.
void HouseScene::StartMove(int index) {
    m_moving     = index;
    m_moveTarget = m_objects[static_cast<std::size_t>(index)]->position;
    BuildObstacleGrid(m_restGrid, index);
}

// One step of the move, before the simulation step: the object goes towards the target, at most m_moveSpeedLimit,
// and the solver gets its new cells and its velocity. The velocity is the real displacement divided by dt, so the
// air at its surface moves exactly as far as the object does. Kept on until the target is reached, also after the
// mouse button is released; then the obstacles are rebuilt once without a velocity.
void HouseScene::AdvanceMove() {
    const auto      start  = std::chrono::steady_clock::now();
    SceneObject&    object = *m_objects[static_cast<std::size_t>(m_moving)];
    const float     dt     = m_solver->params().dt;
    const glm::vec3 before = object.position;
    glm::vec3       delta  = m_moveTarget - before;
    const float     length = glm::length(delta);
    if (length < 1.0e-4f || dt <= 0.0f) {
        m_moving = m_dragging ? m_moving : -1;
        if (m_obstaclesDirty || m_solverMoving) RebuildObstacles();
        m_solverMoving = false;
        return;
    }
    const float limit = m_moveSpeedLimit * dt;
    if (length > limit) delta *= limit / length;
    object.position = before + delta;
    SyncRenderItem(object);

    smoke::ObstacleGrid grid = m_restGrid;
    for (int c = 0; c < 3; ++c) grid.bodyVelocity[c] = delta[c] / (dt * CellSize());  // m/s -> cells/s (D4)
    VoxelizeObject(object, true, grid);
    const double gridMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    m_solver->setObstacles(grid);
    m_solverMoving = true;
    m_moveMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (m_demoMove > 0 && m_frame % 20 == 0) spdlog::info("[HouseScene] move step: obstacles in {:.2f} ms (cells {:.2f})", m_moveMs, gridMs);
}

// D23: turns the fan to the nearest doorway.
void HouseScene::AimFanAtDoor(SceneObject& fan) {
    glm::vec3 best{0.0f};
    float     bestDistance = 1.0e30f;
    for (const glm::vec3& door : kDoors) {
        const glm::vec2 d{door.x - fan.position.x, door.z - fan.position.z};
        if (glm::length(d) < bestDistance) {
            bestDistance = glm::length(d);
            best         = door;
        }
    }
    // Yaw turns +x towards -z (rotation around +y).
    fan.yawDegrees   = glm::degrees(std::atan2(-(best.z - fan.position.z), best.x - fan.position.x));
    fan.pitchDegrees = 0.0f;
    ClampToHouse(fan);
    SyncRenderItem(fan);
    if (fan.fan.solid) m_obstaclesDirty = true;
}

// D25: turns the fan to the nearest window of the room it stands in, and that window becomes the watched one.
void HouseScene::AimFanAtWindow(SceneObject& fan) {
    const int room = RoomAt(fan.position.x, fan.position.z);
    float     bestDistance = 1.0e30f;
    for (int w = 0; w < kWindowCount; ++w) {
        const glm::vec3 c = kWindows[w].Centre();
        const float     d = glm::length(glm::vec2(c.x - fan.position.x, c.z - fan.position.z));
        if (RoomAt(c.x, c.z) != room || d >= bestDistance) continue;
        bestDistance = d;
        m_window     = w;
    }
    m_reading     = {};
    m_readingPeak = {};
    const glm::vec3 to = kWindows[m_window].Centre() - fan.position;
    fan.yawDegrees     = glm::degrees(std::atan2(-to.z, to.x));
    fan.pitchDegrees   = glm::degrees(std::atan2(to.y - kFanFaceOffset.y, glm::length(glm::vec2(to.x, to.z))));
    fan.pitchDegrees   = std::clamp(fan.pitchDegrees, -60.0f, 60.0f);  // the range of the slider
    ClampToHouse(fan);
    SyncRenderItem(fan);
    if (fan.fan.solid) m_obstaclesDirty = true;
}

// Sources and fans live in metres in the scene; the solver wants them relative to the box (SmokeParams.h).
// Positions: (p - boxMin) / boxSize per axis. Radius and reach: a fraction of nx, i.e. metres / boxSize.x,
// because the cells are cubes. Fan speed: m/s -> cells/s by dividing by the cell size h (D4).
void HouseScene::SyncSolverParams() {
    smoke::SmokeParams& p = m_solver->params();
    const float         h = CellSize();
    int sources = 0, fans = 0;
    for (const auto& object : m_objects) {
        if (object->Kind() == SceneObjectKind::Source && sources < kMaxSources) {
            const glm::vec3   rel = (object->position - kBoxMin) / kBoxSize;
            smoke::SmokeSource src;
            src.x = rel.x;
            src.y = rel.y;
            src.z = rel.z;
            src.radius          = object->source.enabled ? object->source.radius / kBoxSize.x : 0.0f;
            src.softEdge        = object->source.softEdge;
            src.densityRate     = object->source.densityRate;
            src.temperatureRate = object->source.temperatureRate;
            if (sources == 0) p.source = src;
            else p.extraSources[static_cast<std::size_t>(sources - 1)] = src;
            ++sources;
        } else if (object->Kind() == SceneObjectKind::Fan && fans < kMaxFans) {
            const glm::vec3 rel = (object->LocalToWorld(kFanFaceOffset) - kBoxMin) / kBoxSize;
            const glm::vec3 dir = object->DirectionToWorld({1.0f, 0.0f, 0.0f});
            smoke::SmokeFan fan;
            fan.x = rel.x;
            fan.y = rel.y;
            fan.z = rel.z;
            fan.dirX = dir.x;
            fan.dirY = dir.y;
            fan.dirZ = dir.z;
            fan.radius   = object->fan.radius / kBoxSize.x;
            fan.reach    = object->fan.reach / kBoxSize.x;
            fan.spread   = object->fan.spread;
            fan.blockedBySolids = true;  // D23: no blowing through walls
            fan.speed    = object->fan.enabled ? object->fan.speed / h : 0.0f;
            fan.response = object->fan.response;
            p.fans[static_cast<std::size_t>(fans)] = fan;
            ++fans;
        }
    }
    if (sources == 0) p.source.radius = 0.0f;
    p.extraSourceCount = std::max(0, sources - 1);
    p.fanCount         = fans;
    // D25: what is left in the house after the last source has stopped fades too, or it would circulate for ever
    // in the closed solver box. Not while a source emits (the spread of D23 is unchanged), not with closed windows.
    p.fadeRate  = m_windowsOpen && !AnySourceEmitting() ? m_fadeRate : 0.0f;
    p.fadeFloor = kFadeFloor;
}

// ─── Mouse and keys ──────────────────────────────────────────────────────────

void HouseScene::ClampToHouse(SceneObject& object) const {
    glm::vec3 lo, hi;
    object.WorldBounds(lo, hi);
    const glm::vec3 houseMax = kHouseMin + kHouseSize;
    for (int axis : {0, 2}) {
        if (hi[axis] - lo[axis] >= kHouseSize[axis]) continue;  // bigger than the house: leave it
        if (lo[axis] < kHouseMin[axis]) object.position[axis] += kHouseMin[axis] - lo[axis];
        else if (hi[axis] > houseMax[axis]) object.position[axis] -= hi[axis] - houseMax[axis];
    }
    if (object.Kind() != SceneObjectKind::Source && lo.y < 0.0f) object.position.y -= lo.y;
}

namespace {

// Only furniture and fans with a solid body are in the obstacle grid; moving a source or an ordinary fan changes
// only SmokeParams (SyncSolverParams), so it must not trigger a rebuild (~85 ms on 0.075 m cells).
bool AffectsObstacles(const SceneObject& object) {
    return object.Kind() == SceneObjectKind::Furniture || (object.Kind() == SceneObjectKind::Fan && object.fan.solid);
}

// True when the mouse is over one of the panels. ImGui's WantCaptureMouse cannot be used for this: the Renderer
// covers the whole 3D view with a transparent ImGui window for its HUD ("##VP_Overlay", RendererUI.cpp), so
// WantCaptureMouse is true everywhere, and the Renderer's InputManager then also hides the left button. So we ask
// ImGui which window is under the mouse and ignore that overlay, unless one of its HUD items is hovered.
bool MouseOverPanel() {
    const ImGuiContext* context = ImGui::GetCurrentContext();
    if (context == nullptr || context->HoveredWindow == nullptr) return false;
    const ImGuiWindow* root = context->HoveredWindow->RootWindow;
    if (root != nullptr && std::strcmp(root->Name, "##VP_Overlay") == 0) return context->HoveredId != 0;
    return true;
}

} // namespace

// Left click picks the nearest object under the mouse (ray / bounding box) and drags it over a horizontal plane
// at its own height; the obstacles are rebuilt when the button is released. R turns the selection by 90 degrees,
// Delete removes it. Clicks on panels and the right button (camera look) are left alone. The left button is read
// from GLFW directly, because the Renderer's InputManager hides it whenever ImGui wants the mouse (see above).
void HouseScene::HandleMouse(IInputProvider& input) {
    const ImGuiIO&  io = ImGui::GetIO();
    const glm::vec2 mouse{io.MousePos.x, io.MousePos.y};
    const glm::vec2 display{io.DisplaySize.x, io.DisplaySize.y};
    GLFWwindow*     window    = glfwGetCurrentContext();
    const bool      leftDown  = window != nullptr && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool      leftPress = leftDown && !m_leftWasDown;
    m_leftWasDown             = leftDown;
    const bool lookMode = input.IsMouseCaptured() ||
                          (window != nullptr && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS);
    if (display.x <= 0.0f || display.y <= 0.0f) return;

    if (leftPress && !lookMode && !MouseOverPanel()) {
        const Ray ray  = RayThroughPixel(GetCamera().GetViewProjection(), mouse, display);
        int       best = -1;
        float     bestDistance = 1e30f;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i) {
            glm::vec3 lo, hi;
            m_objects[static_cast<std::size_t>(i)]->WorldBounds(lo, hi);
            const float t = RayBoxDistance(ray, lo, hi);
            if (t >= 0.0f && t < bestDistance) {
                bestDistance = t;
                best         = i;
            }
        }
        m_selected = best;
        if (best >= 0) {
            SceneObject& object = *m_objects[static_cast<std::size_t>(best)];
            m_dragHeight        = object.position.y;
            glm::vec3 hit;
            if (RayHorizontalPlane(ray, m_dragHeight, hit)) {
                m_dragOffset = {object.position.x - hit.x, object.position.z - hit.z};
                m_dragging   = true;
                m_dragMoved  = false;
            }
        }
    }

    if (m_dragging && m_selected >= 0) {
        if (leftDown) {
            const Ray ray = RayThroughPixel(GetCamera().GetViewProjection(), mouse, display);
            glm::vec3 hit;
            if (RayHorizontalPlane(ray, m_dragHeight, hit)) {
                SceneObject& object = *m_objects[static_cast<std::size_t>(m_selected)];
                const glm::vec3 before = object.position;
                object.position.x = hit.x + m_dragOffset.x;
                object.position.z = hit.z + m_dragOffset.y;
                ClampToHouse(object);
                if (object.position != before) m_dragMoved = true;
                // D23: what the smoke collides with follows the mouse at a limited speed (AdvanceMove), so that it
                // pushes the smoke instead of jumping over it. Everything else, and a paused scene, moves at once.
                if (AffectsObstacles(object) && m_state.enabled && !m_state.paused) {
                    const glm::vec3 target = object.position;
                    object.position        = before;
                    if (m_moving != m_selected && target != before) StartMove(m_selected);
                    m_moveTarget = target;
                } else {
                    if (m_moving == m_selected) m_moving = -1;
                    SyncRenderItem(object);
                }
            }
        } else {
            m_dragging = false;
            if (m_dragMoved && m_moving < 0 && AffectsObstacles(*m_objects[static_cast<std::size_t>(m_selected)]))
                m_obstaclesDirty = true;
        }
    }

    if (m_selected >= 0 && !input.ShouldBlockKeyboard()) {
        SceneObject& object = *m_objects[static_cast<std::size_t>(m_selected)];
        if (input.IsKeyPressed(GLFW_KEY_R) && object.Kind() != SceneObjectKind::Source) {
            object.yawDegrees = std::fmod(object.yawDegrees + 90.0f, 360.0f);
            ClampToHouse(object);
            SyncRenderItem(object);
            if (AffectsObstacles(object)) m_obstaclesDirty = true;
        }
        if (input.IsKeyPressed(GLFW_KEY_DELETE)) RemoveSceneObject(m_selected);
        else if (input.IsKeyPressed(GLFW_KEY_ESCAPE)) m_selected = -1;
    }
}

// ─── Frame ───────────────────────────────────────────────────────────────────

void HouseScene::OnUpdate(float deltaTime, IInputProvider& input) {
    if (m_screenshotCountdown > 0 && --m_screenshotCountdown == 0) {
        if (SaveWindowPng(m_screenshotPath)) spdlog::info("[HouseScene] screenshot saved: {}", m_screenshotPath);
    }
    glm::vec3 moveDirection{0.0f};
    UpdateStandardCameraAndPlayer(deltaTime, input, m_cameraAnchor, moveDirection, 0.0f);
    HandleMouse(input);
    if (input.IsKeyPressed(GLFW_KEY_F12) && m_screenshotCountdown == 0) {
        m_screenshotPath      = "house_screenshot_" + std::to_string(m_screenshotIndex++) + ".png";
        m_screenshotCountdown = 2;
    }

    ++m_frame;
    if (m_demoMove > 0 && m_frame == m_demoMove) {  // SMOKE_HOUSE_MOVE
        const bool chair = std::getenv("SMOKE_HOUSE_MOVE_CHAIR") != nullptr;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
            if (m_objects[static_cast<std::size_t>(i)]->Name() == (chair ? "Stolica" : "Ormar")) {
                SceneObject& object = *m_objects[static_cast<std::size_t>(i)];
                object.position     = {-4.6f, 0.0f, -2.7f};
                SyncRenderItem(object);
                StartMove(i);
                m_moveTarget = {-0.2f, 0.0f, -2.7f};
                break;
            }
    }
    const bool running = m_state.enabled && !m_state.paused;
    if (m_obstaclesDirty && m_moving < 0 && !m_dragging) RebuildObstacles();
    if (m_moving >= 0 && running) AdvanceMove();
    // One step per frame with the solver's own dt (decision D17), as in SmokeScene.
    if (running) {
        StepSimulation();
        if (m_logRooms && m_frame % 100 == 0) LogRooms();
    }
}

void HouseScene::StepSimulation() {
    SyncSolverParams();
    m_solver->step();
    m_densityDirty = true;
    const float dt = m_solver->params().dt;
    for (auto& object : m_objects)
        if (object->Kind() == SceneObjectKind::Source) object->source.Advance(dt);
    MeasureWindow();
}

void HouseScene::RestartTimers() {
    for (auto& object : m_objects)
        if (object->Kind() == SceneObjectKind::Source) object->source.Restart();
    m_reading     = {};
    m_readingPeak = {};
}

bool HouseScene::AnySourceEmitting() const {
    return std::any_of(m_objects.begin(), m_objects.end(), [](const auto& o) {
        return o->Kind() == SceneObjectKind::Source && o->source.enabled && o->source.radius > 0.0f;
    });
}

void HouseScene::ResetSimulation() {
    m_solver->reset();
    RestartTimers();
    m_densityDirty = true;
}

// ─── Windows (D25) ───────────────────────────────────────────────────────────

// Outside, beside the watched window, so that the plume is seen from the side. The simulation is not touched.
void HouseScene::SetupWindowCamera() {
    SetupCamera(false);
    const Window&   window = kWindows[m_window];
    const glm::vec3 centre = window.Centre();
    glm::vec3       eye    = centre;
    eye[window.axis] += window.side * 2.3f;
    eye[2 - window.axis] += 2.8f;
    eye.y = 2.1f;
    const glm::vec3 look = centre - eye;
    Camera camera = GetCamera();
    camera.SetPosition(eye);
    camera.SetOrientation(glm::degrees(std::atan2(look.z, look.x)), -5.0f);
    SetCamera(camera);
    m_cameraAnchor = camera.GetPosition();
    m_showCeiling  = true;
    SetHouseItemVisible(m_ceiling.item, true);
}

// Mean density in three boxes with the cross section of the opening: half a metre of the room in front of it, the
// opening itself (between the two faces of the wall) and the air outside, up to where it starts to fade.
void HouseScene::MeasureWindow() {
    const smoke::DensityView v      = m_solver->density();
    const float              h      = CellSize();
    const Window&            window = kWindows[m_window];
    auto mean = [&](float from, float to) {  // metres outwards from the inner face of the wall
        glm::vec3   lo = window.Min(), hi = lo + window.Size();
        const float face = window.side < 0.0f ? hi[window.axis] : lo[window.axis];
        lo[window.axis]  = face + std::min(window.side * from, window.side * to);
        hi[window.axis]  = face + std::max(window.side * from, window.side * to);
        int       first[3], last[3];
        const int n[3] = {v.nx, v.ny, v.nz};
        for (int c = 0; c < 3; ++c) {  // the cells whose centre is inside
            first[c] = std::max(0, static_cast<int>(std::ceil((lo[c] - kBoxMin[c]) / h - 0.5f)));
            last[c]  = std::min(n[c] - 1, static_cast<int>(std::floor((hi[c] - kBoxMin[c]) / h - 0.5f)));
        }
        double    sum   = 0.0;
        long long count = 0;
        for (int k = first[2]; k <= last[2]; ++k)
            for (int j = first[1]; j <= last[1]; ++j)
                for (int i = first[0]; i <= last[0]; ++i, ++count) sum += v.origin[i + v.strideJ * j + v.strideK * k];
        return count > 0 ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f;
    };
    m_reading = {mean(-0.5f, 0.0f), mean(0.0f, Window::kWall), mean(Window::kWall, kClearAir)};
    m_readingPeak.inside  = std::max(m_readingPeak.inside, m_reading.inside);
    m_readingPeak.opening = std::max(m_readingPeak.opening, m_reading.opening);
    m_readingPeak.outside = std::max(m_readingPeak.outside, m_reading.outside);
}

// SMOKE_HOUSE_LOG: the sum of the density in every room and outside, so that the spread is measured, not guessed.
void HouseScene::LogRooms() const {
    const smoke::DensityView v = m_solver->density();
    const float              h = CellSize();
    double sum[5] = {};  // living room, kitchen, bedroom, study, outside
    for (int k = 0; k < v.nz; ++k)
        for (int i = 0; i < v.nx; ++i) {
            const float x = kBoxMin.x + (static_cast<float>(i) + 0.5f) * h, z = kBoxMin.z + (static_cast<float>(k) + 0.5f) * h;
            const bool  in = x > kHouseMin.x && x < kHouseMin.x + kHouseSize.x && z > kHouseMin.z && z < kHouseMin.z + kHouseSize.z;
            const int   room = !in ? 4 : RoomAt(x, z);
            for (int j = 0; j < v.ny; ++j) sum[room] += v.origin[i + v.strideJ * j + v.strideK * k];
        }
    spdlog::info("[HouseScene] frame {}: living {:.0f} kitchen {:.0f} bedroom {:.0f} study {:.0f} outside {:.0f}", m_frame,
                 sum[0], sum[1], sum[2], sum[3], sum[4]);
    spdlog::info("[HouseScene] window {}, mean density: room {:.4f} opening {:.4f} outside {:.4f}", m_window,
                 m_reading.inside, m_reading.opening, m_reading.outside);
    for (const auto& object : m_objects)
        if (object->Kind() == SceneObjectKind::Source && object->source.timed)
            spdlog::info("[HouseScene] timer of {}: {:.2f} s left, {}", object->Name(), object->source.Remaining(),
                         object->source.enabled ? "emitting" : "off");
}

void HouseScene::OnPostRender() {
    // Called after the opaque objects (house, furniture, fans) are in the HDR buffer: their depth hides the
    // smoke behind them (D13), and the camera may be inside the box (volume_raymarch.frag starts the ray at it).
    if (m_state.enabled) {
        if (m_densityDirty) {
            const auto start = std::chrono::steady_clock::now();
            m_densityTexture.Upload(m_solver->density());
            m_state.uploadMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            m_densityDirty = false;
        }
        m_volumePass.Draw(GetCamera(), m_densityTexture, kBoxMin, kBoxSize, m_view, -m_lightDirection, m_lightColor);
    }
    if (m_state.showOutline) m_outline.Draw(GetCamera(), kBoxMin, kBoxSize, {0.55f, 0.62f, 0.70f});
    DrawOverlays();
}

// ─── Drawing ─────────────────────────────────────────────────────────────────

// The jet of every fan as a closed cone frustum along +x, in metres from the fan's face. Rebuilt only when a fan's
// radius, reach or spread changes (DrawOverlays).
std::shared_ptr<Mesh> HouseScene::BuildFanRegionMesh(const FanSettings& fan) {
    const float r0 = fan.radius, r1 = fan.radius + fan.spread * fan.reach, length = fan.reach;
    constexpr int          kSegments = 24;
    std::vector<glm::vec3> positions;
    std::vector<std::uint32_t> indices;
    for (int s = 0; s < kSegments; ++s) {
        const float a = 2.0f * 3.14159265f * static_cast<float>(s) / kSegments;
        positions.push_back({0.0f, r0 * std::cos(a), r0 * std::sin(a)});
        positions.push_back({length, r1 * std::cos(a), r1 * std::sin(a)});
    }
    const std::uint32_t c0 = static_cast<std::uint32_t>(positions.size());
    positions.push_back({0.0f, 0.0f, 0.0f});
    positions.push_back({length, 0.0f, 0.0f});
    for (std::uint32_t s = 0; s < kSegments; ++s) {
        const std::uint32_t n = (s + 1) % kSegments;
        indices.insert(indices.end(), {2 * s, 2 * n, 2 * n + 1, 2 * s, 2 * n + 1, 2 * s + 1});
        indices.insert(indices.end(), {c0, 2 * n, 2 * s, c0 + 1, 2 * s + 1, 2 * n + 1});
    }
    return BuildFlatMesh(positions, indices, true, "FanReach");
}

void HouseScene::DrawOverlays() {
    const Camera& camera = GetCamera();
    if (m_selected >= 0) {
        const SceneObject& selected = *m_objects[static_cast<std::size_t>(m_selected)];
        if (selected.Kind() == SceneObjectKind::Source) {
            // D24: three thin circles instead of a filled ball, which looked like a thing the smoke comes out of.
            if (m_showSourceMarker)
                m_outline.DrawSphere(camera, selected.position, selected.source.radius,
                                     selected.source.enabled ? glm::vec3(1.0f, 0.55f, 0.15f) : glm::vec3(0.4f));
        } else {
            glm::vec3 lo, hi;
            selected.WorldBounds(lo, hi);
            m_outline.Draw(camera, lo, hi - lo, {1.0f, 0.85f, 0.2f});
        }
    }
    if (m_showWindowFrame)
        m_outline.Draw(camera, kWindows[m_window].Min(), kWindows[m_window].Size(), {0.15f, 0.55f, 1.0f});
    if (!m_overlayShader || !m_overlayShader->IsValid()) return;

    const GLboolean hadCull = glIsEnabled(GL_CULL_FACE);
    GLint           cullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &cullMode);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // premultiplied, like the smoke
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);  // every mesh holds both windings; this keeps the side facing the camera

    m_overlayShader->Bind();
    m_overlayShader->SetUniform("u_ViewProj", camera.GetViewProjection());
    m_overlayShader->SetUniform("u_ToLight", glm::normalize(-m_lightDirection));
    auto draw = [&](const Mesh* mesh, const glm::mat4& model, const glm::vec3& colour, float alpha) {
        if (!mesh) return;
        m_overlayShader->SetUniform("u_Model", model);
        m_overlayShader->SetUniform("u_Color", colour);
        m_overlayShader->SetUniform("u_Alpha", alpha);
        mesh->DrawAll();
    };
    // Window glass: a faint blue pane (the sky shows through it); none in an open window.
    if (!m_windowsOpen) draw(m_glass.RenderMesh(), glm::mat4(1.0f), {0.70f, 0.85f, 1.0f}, 0.12f);
    for (const auto& object : m_objects) {
        switch (object->Kind()) {
            case SceneObjectKind::Source: break;  // an outline, drawn above
            case SceneObjectKind::Fan:
                if (m_showFanReach && object->fan.enabled) {
                    // Rotation without the object's scale: reach and radius are metres of their own.
                    const glm::vec3 face = object->LocalToWorld(kFanFaceOffset);
                    Transform reach;
                    reach.SetTranslation(face);
                    reach.SetRotation(object->MakeTransform().GetRotation());
                    FanSettings& f = object->fan;
                    const glm::vec3 shape{f.radius, f.reach, f.spread};
                    if (!object->regionMesh || object->regionShape != shape) {
                        object->regionMesh  = BuildFanRegionMesh(f);
                        object->regionShape = shape;
                    }
                    draw(object->regionMesh.get(), reach.GetModelMatrix(), {0.35f, 0.65f, 1.0f}, 0.12f);
                }
                break;
            case SceneObjectKind::Furniture:
                if (object->mode == 2) draw(object->RenderMesh(), object->Model(), {0.75f, 0.55f, 0.25f}, 0.45f);
                break;
        }
    }
    ShaderProgram::Unbind();

    glCullFace(static_cast<GLenum>(cullMode));
    if (!hadCull) glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
}

} // namespace smokeviz
