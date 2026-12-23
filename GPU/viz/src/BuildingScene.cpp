#include "BuildingScene.h"

#include "smoke/SmokeSolver.h"
#include "smokeviz/MeshBuild.h"
#include "smokeviz/SolverSetup.h"

#include "assets/AssetImporter.h"
#include "core/Material.h"
#include "core/Mesh.h"
#include "core/ShaderProgram.h"
#include "scene/LightBuilder.h"

#include <glad/glad.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <string>

using namespace smoke::scenes;

namespace {

// 0.1 m: walls two cells thick; 1/15 m: three cells.
constexpr float       kCells[]      = {0.1f, 1.0f / 15.0f};
constexpr const char* kCellLabels[] = {"0.100 m (240x64x192)", "0.067 m (360x96x288)"};
constexpr glm::vec3   kFanFace{0.10f, 1.10f, 0.0f};  // centre of the fan's face in fan.obj (HouseScene.cpp)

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
    PointLight fire;
    float      radius = 0.0f;
    fire.position  = vec(buildingSource(0, radius)) + glm::vec3(0.0f, 0.6f, 0.0f);
    fire.color     = {1.0f, 0.45f, 0.12f};
    fire.intensity = 8.0f;
    fire.radius    = 7.0f;
    fire.name      = "BuildingFire";
    lights.AddPointLight(fire);

    SetView(View::Outside);
    ReadDemoSettings();
    SetWallsTransparent(m_wallsTransparent);
    UpdateObstacles();
    const smoke::GridSize g = m_solver->gridSize();
    spdlog::info("[BuildingScene] grid {}x{}x{}, {} solid cells, obstacles in {:.1f} ms", g.nx, g.ny, g.nz,
                 m_fixed.count(smoke::CellType::Solid), m_obstacleMs);
    return true;
}

// Unattended checks (with SMOKE_SCENE_SHOT_*, main.cpp):
//   SMOKE_BUILDING_VIEW=outside|corridor|stairs|fire   SMOKE_BUILDING_SOLID=1  opaque walls
//   SMOKE_BUILDING_DOOR=N   at frame N the fire door closes    SMOKE_BUILDING_LOG=1  smoke per zone every 100 frames
void BuildingScene::ReadDemoSettings() {
    if (const char* v = std::getenv("SMOKE_BUILDING_VIEW")) {
        const std::string view = v;
        SetView(view == "corridor" ? View::Corridor : view == "stairs" ? View::Stairs : view == "fire" ? View::Fire : View::Outside);
    }
    if (std::getenv("SMOKE_BUILDING_SOLID")) m_wallsTransparent = false;
    if (const char* n = std::getenv("SMOKE_BUILDING_DOOR")) m_demoDoor = std::max(1, std::atoi(n));
    m_logZones = std::getenv("SMOKE_BUILDING_LOG") != nullptr;
}

void BuildingScene::LoadMeshes() {
    m_baseMaterial = std::make_shared<Material>(m_meshShader);
    m_baseMaterial->SetVec4("u_TintColor", {1.0f, 1.0f, 1.0f, 1.0f});
    m_baseMaterial->SetFloat("u_AoStrength", 1.0f);
    const auto add = [&](PartMesh& part, const Mesh* mesh, const char* name, const glm::vec3& colour) {
        part.colour   = colour;
        part.material = std::make_unique<MaterialInstance>(m_baseMaterial);
        part.material->SetName(name);
        part.material->SetVec3("u_AlbedoColor", colour);
        part.material->SetFloat("u_MetallicValue", 0.0f);
        part.material->SetFloat("u_RoughnessValue", 0.8f);
        part.material->SetVec3("u_EmissiveColor", glm::vec3(0.0f));
        part.material->SetFloat("u_EmissiveStrength", 1.0f);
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
        {Part::Wood, {0.48f, 0.30f, 0.17f}},      {Part::Fabric, {0.24f, 0.36f, 0.58f}},
        {Part::Appliance, {0.86f, 0.86f, 0.84f}}, {Part::Rail, {0.25f, 0.25f, 0.28f}}};
    std::map<Part, Soup> soups;
    for (const Block& b : buildingBlocks()) soups[b.part].Add(b.lo, b.hi);
    for (const auto& [part, soup] : soups) {
        PartMesh& target = m_parts[part];
        target.mesh      = soup.Build("BuildingPart");
        add(target, target.mesh.get(), "mat_building_part", colours.at(part));
    }
    Soup ground, door, glass[2];
    ground.Add({-45.0f, -0.35f, -45.0f}, {45.0f, -0.15f, 45.0f});
    m_ground.mesh = ground.Build("BuildingGround");
    add(m_ground, m_ground.mesh.get(), "mat_building_ground", {0.30f, 0.52f, 0.22f});
    BuildingState closed;
    closed.door       = 0.0f;
    const Block leaf  = buildingDoor(closed);
    door.Add(leaf.lo, leaf.hi);
    m_door.mesh = door.Build("BuildingDoor");
    add(m_door, m_door.mesh.get(), "mat_building_door", {0.75f, 0.16f, 0.12f});

    std::string error;
    if (!m_fanModel.Load(std::string(SMOKE_ASSET_DIR) + "/house/fan.obj", "Ventilator", smokeviz::SceneObjectKind::Fan, &error))
        throw std::runtime_error("fan.obj: " + error);
    for (std::size_t n = 0; n < 2; ++n) {
        add(m_fans[n], m_fanModel.RenderMesh(), "mat_building_fan", {0.20f, 0.30f, 0.42f});
        GetObject(m_fans[n].item).transform.SetTranslation(vec(buildingFans()[n].face) - kFanFace);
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
}

void BuildingScene::SetView(View view) {
    Camera camera(CameraMode::FreeFly);
    switch (view) {
        case View::Outside:
            camera.SetPosition({-11.0f, 14.0f, -24.0f});
            camera.SetOrientation(66.0f, -28.0f);
            break;
        case View::Corridor:
            camera.SetPosition({-10.4f, 1.6f, 0.0f});
            camera.SetOrientation(0.0f, -4.0f);
            break;
        case View::Stairs:
            camera.SetPosition({-2.9f, 4.9f, 1.9f});
            camera.SetOrientation(52.0f, -28.0f);
            break;
        case View::Fire:
            camera.SetPosition({-4.2f, 1.7f, -2.0f});
            camera.SetOrientation(218.0f, -10.0f);
            break;
    }
    camera.SetFOV(view == View::Outside ? 50.0f : 75.0f);
    camera.SetClipPlanes(0.05f, 200.0f);
    SetCamera(camera);
    m_cameraFreeFlySpeed = 4.0f;
    m_cameraAnchor       = camera.GetPosition();
    m_wallsTransparent   = view == View::Outside;
}

void BuildingScene::SetWallsTransparent(bool transparent) {
    m_wallsTransparent = transparent;
    for (auto& [part, mesh] : m_parts)
        if (isWall(part)) GetObject(mesh.item).flags.visible = !transparent;
}

// The door is the only thing that moves; everything else is kept in m_fixed.
void BuildingScene::UpdateObstacles() {
    const auto start = std::chrono::steady_clock::now();
    if (m_fixedDirty) buildingObstacles(m_building, m_solver->gridSize(), m_fixed);
    const float         velocity = moveBuildingDoor(m_building, m_solver->params().dt);
    smoke::ObstacleGrid grid     = m_fixed;
    addBuildingDoor(m_building, velocity, grid);
    m_solver->setObstacles(grid);
    m_doorMoving = velocity != 0.0f;
    m_fixedDirty = false;
    BuildingState closed;
    closed.door = 0.0f;
    GetObject(m_door.item).transform.SetTranslation({buildingDoor(m_building).lo.x - buildingDoor(closed).lo.x, 0.0f, 0.0f});
    m_obstacleMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void BuildingScene::Step() {
    // m_doorMoving: one more update after the door has stopped takes its velocity away.
    if (m_fixedDirty || m_doorMoving || m_building.door != m_building.doorGoal) UpdateObstacles();
    m_solver->step();
}

void BuildingScene::OnUpdate(float deltaTime, IInputProvider& input) {
    glm::vec3 moveDirection{0.0f};
    UpdateStandardCameraAndPlayer(deltaTime, input, m_cameraAnchor, moveDirection, 0.0f);
    ++m_frame;
    if (m_demoDoor > 0 && m_frame == m_demoDoor) m_building.doorGoal = 0.0f;
    if (!m_state.paused) Step();
    if (m_logZones && m_frame % 100 == 0) LogZones();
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
    spdlog::info("[BuildingScene] frame {}: burning room {:.0f}, corridor {:.0f}, rest of the ground floor {:.0f}, upper floor {:.0f}, outside {:.0f}; "
                 "door {:.2f}, obstacles {:.1f} ms", m_frame, fire, corridor, ground, upper, outside, m_building.door, m_obstacleMs);
}

void BuildingScene::OnPostRender() {
    if (m_state.enabled) {
        m_densityTexture.Upload(m_solver->density());
        m_volumePass.Draw(GetCamera(), m_densityTexture, vec(kBuildingBoxMin), vec(kBuildingBoxSize), m_view,
                          -m_lightDirection, m_lightColor);
    }
    if (m_state.showOutline) m_outline.Draw(GetCamera(), vec(kBuildingBoxMin), vec(kBuildingBoxSize), {0.55f, 0.62f, 0.70f});
    DrawOverlays();
}

// Glass, and the walls when they are transparent: after the smoke, so it stays visible through them.
void BuildingScene::DrawOverlays() {
    for (int n = 0; n < 3; ++n) {
        float           radius = 0.0f;
        const glm::vec3 centre = vec(buildingSource(n, radius));
        if (m_building.sources[static_cast<std::size_t>(n)]) m_outline.DrawSphere(GetCamera(), centre, radius, {1.0f, 0.5f, 0.1f});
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
        for (const auto& [part, mesh] : m_parts)
            if (isWall(part)) draw(mesh.mesh.get(), mesh.colour, part == Part::InnerWall ? 0.16f : 0.09f);
    for (std::size_t s = 0; s < 2; ++s)
        if (!m_building.windowsOpen[s]) draw(m_glass[s].get(), {0.55f, 0.80f, 1.0f}, 0.25f);
    ShaderProgram::Unbind();
    if (!hadCull) glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
}

void BuildingScene::OnImGuiRender() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - 15.0f, 60.0f), ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(330.0f, 0.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Zgrada (pozar)");
    const smoke::GridSize g = m_solver->gridSize();
    ImGui::Text("Korak %lld   mreza %d x %d x %d", m_solver->stepCount(), g.nx, g.ny, g.nz);
    if (ImGui::Button(m_state.paused ? "Nastavi" : "Pauza")) m_state.paused = !m_state.paused;
    ImGui::SameLine();
    if (ImGui::Button("Jedan korak")) Step();
    ImGui::SameLine();
    if (ImGui::Button("Reset")) m_solver->reset();
    if (ImGui::Combo("Celija", &m_resolution, kCellLabels, 2)) {
        m_solver->resize(buildingGrid(kCells[m_resolution]));
        m_fixedDirty = true;
        buildingParams(m_building, m_solver->gridSize(), m_solver->params());
        UpdateObstacles();
    }

    ImGui::SeparatorText("Pogled");
    if (ImGui::Button("Izvana")) SetView(View::Outside);
    ImGui::SameLine();
    if (ImGui::Button("Hodnik")) SetView(View::Corridor);
    ImGui::SameLine();
    if (ImGui::Button("Stepeniste")) SetView(View::Stairs);
    ImGui::SameLine();
    if (ImGui::Button("Pozar")) SetView(View::Fire);
    ImGui::Checkbox("Prozirni zidovi", &m_wallsTransparent);
    SetWallsTransparent(m_wallsTransparent);

    ImGui::SeparatorText("Zgrada");
    bool doorOpen = m_building.doorGoal > 0.5f;
    if (ImGui::Checkbox("Protivpozarna vrata otvorena", &doorOpen)) m_building.doorGoal = doorOpen ? 1.0f : 0.0f;
    if (ImGui::Checkbox("Prozori u prizemlju otvoreni", &m_building.windowsOpen[0])) m_fixedDirty = true;
    if (ImGui::Checkbox("Prozori na spratu otvoreni", &m_building.windowsOpen[1])) m_fixedDirty = true;
    constexpr const char* sources[] = {"Pozar u kuhinji", "Tinjanje u ostavi", "Pozar u uredu (sprat)"};
    bool changed = false;
    for (std::size_t n = 0; n < 3; ++n) changed |= ImGui::Checkbox(sources[n], &m_building.sources[n]);
    changed |= ImGui::Checkbox("Ventilator u hodniku", &m_building.fans[0]);
    changed |= ImGui::Checkbox("Ventilator na spratu", &m_building.fans[1]);
    if (changed) {  // only sources and fans: the settings below stay as the user left them
        smoke::SmokeParams  fresh;
        smoke::SmokeParams& p = m_solver->params();
        buildingParams(m_building, g, fresh);
        p.source       = fresh.source;
        p.extraSources = fresh.extraSources;
        p.fans         = fresh.fans;
    }
    if (ImGui::CollapsingHeader("Simulacija")) {
        smokeviz::DrawSimulationParams(m_solver->params());
        smokeviz::DrawStepTimings(*m_solver, 0.0);
    }
    if (ImGui::CollapsingHeader("Prikaz")) smokeviz::DrawViewSettings(m_view, &m_state.showOutline);
    ImGui::End();
}
