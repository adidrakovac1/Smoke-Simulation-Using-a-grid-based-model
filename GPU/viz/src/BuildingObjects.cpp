// The building scene, part 2: the objects that the user places (D33). Adapted from Integration/src/HouseScene.cpp (D22
// to D25), which is a part of the CPU version; new here are the two storeys and the fire door.
#include "BuildingScene.h"

#include "smoke/SmokeSolver.h"
#include "smokeviz/MousePicker.h"

#include "core/IInputProvider.h"
#include "core/Material.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

using namespace smoke::scenes;

namespace {

constexpr glm::vec3 kFanFace{0.10f, 1.10f, 0.0f};  // centre of the fan's face in fan.obj
constexpr float     kMarkerRadius = 0.10f;         // radius of source_marker.obj

glm::vec3 vec(const Vec3& v) { return {v.x, v.y, v.z}; }

int storeyOf(const glm::vec3& p) { return p.y > kStorey - 0.1f ? 1 : 0; }

// Three columns (west, middle, east) of south rooms, corridor and north rooms on each storey.
int roomOf(const glm::vec3& p) {
    const int column = p.x < -3.6f ? 0 : p.x > 3.6f ? 2 : 1, row = p.z < -1.3f ? 0 : p.z > 1.3f ? 2 : 1;
    return 9 * storeyOf(p) + 3 * row + (row == 1 ? 0 : column);
}

// What the smoke collides with. Moving anything else changes only SmokeParams.
bool isObstacle(const smokeviz::SceneObject& o) {
    return o.Kind() == smokeviz::SceneObjectKind::Furniture ||
           (o.Kind() == smokeviz::SceneObjectKind::Fan && o.fan.solid);
}

// The Renderer covers the 3D view with a transparent window for its HUD, so WantCaptureMouse is always true
// (HouseScene.cpp): ask which window is really under the mouse.
bool mouseOverPanel() {
    const ImGuiContext* context = ImGui::GetCurrentContext();
    if (context == nullptr || context->HoveredWindow == nullptr) return false;
    const ImGuiWindow* root = context->HoveredWindow->RootWindow;
    if (root != nullptr && std::strcmp(root->Name, "##VP_Overlay") == 0) return context->HoveredId != 0;
    return true;
}

} // namespace

BuildingScene::Object* BuildingScene::AddObjectOfKind(Kind kind, const std::string& path, const std::string& name,
                                                      const glm::vec3& position) {
    if (kind == Kind::Source && CountKind(kind) >= smoke::kMaxSources) return nullptr;
    if (kind == Kind::Fan && CountKind(kind) >= smoke::kMaxFans) return nullptr;
    auto        object = std::make_unique<Object>();
    std::string error;
    if (!object->Load(path, name, kind, &error)) {
        m_message = "Greska (" + path + "): " + error;
        spdlog::warn("[BuildingScene] {}", m_message);
        return nullptr;
    }
    m_message.clear();
    object->position = position;
    if (kind != Kind::Source) {  // a source is not drawn: only its smoke is seen
        const MaterialInstance* material = m_otherMaterial.get();
        for (const auto& [file, own] : m_modelMaterials)
            if (path.ends_with("/" + file)) material = own.get();
        RenderItem item;
        item.meshMulti           = object->RenderMesh();
        item.material            = material;
        item.flags.castShadow    = false;
        item.flags.receiveShadow = false;
        if (m_freeItems.empty()) {
            object->item = static_cast<long long>(AddObject(item));
        } else {
            object->item = static_cast<long long>(m_freeItems.back());
            m_freeItems.pop_back();
            GetObject(static_cast<std::size_t>(object->item)) = item;
        }
    }
    if (kind == Kind::Fan) {
        // A stronger and narrower jet than in the house (3 m/s, 0.3 m, 0.2): measured beside the kitchen fire, 60 steps, it
        // carries the smoke 2.4 m instead of 0.5 m. Tilted up, because away from the fire the smoke is only under the ceiling:
        // with 35 degrees instead of 15 a fan moves about a third more smoke, standing or dragged (GPU-009).
        object->fan.speed    = 6.0f;
        object->fan.radius   = 0.5f;
        object->fan.spread   = 0.05f;
        object->fan.response = 8.0f;
        object->pitchDegrees = kFanTilt;
        object->fan.solid    = true;  // its body pushes the smoke when it is dragged, as furniture does (D23)
    }
    ClampToStorey(*object);
    SyncRenderItem(*object);
    m_objects.push_back(std::move(object));
    m_selected = static_cast<int>(m_objects.size()) - 1;
    if (isObstacle(*m_objects.back())) m_restDirty = true;
    return m_objects.back().get();
}

void BuildingScene::RemoveObject(int index) {
    if (index < 0 || index >= static_cast<int>(m_objects.size())) return;
    const Object& object = *m_objects[static_cast<std::size_t>(index)];
    if (object.item >= 0) {
        // Scene cannot remove an item: hide the slot and reuse it. It must not keep pointing at the mesh that is freed.
        RenderItem& item   = GetObject(static_cast<std::size_t>(object.item));
        item.flags.visible = false;
        item.meshMulti     = m_ground.mesh.get();
        m_freeItems.push_back(static_cast<std::size_t>(object.item));
    }
    if (object.Kind() == Kind::Source) {  // the sources after it move up one place, and their colours with them
        auto&      rgb   = smoke::gpuSceneSettings().colours.rgb;
        const auto first = rgb.begin() + SourceNumber(index);
        std::rotate(first, first + 1, rgb.end());
    }
    if (isObstacle(object)) m_restDirty = true;
    m_objects.erase(m_objects.begin() + index);
    if (m_moving >= 0) m_restDirty = true;
    m_selected = m_selected == index ? -1 : m_selected > index ? m_selected - 1 : m_selected;
    m_moving   = -1;
    m_dragging = false;
}

void BuildingScene::SyncRenderItem(Object& object) {
    if (object.Kind() == Kind::Source) object.scale = std::max(object.source.radius, 0.01f) / kMarkerRadius;
    if (object.item < 0) return;
    RenderItem& item = GetObject(static_cast<std::size_t>(object.item));
    item.transform   = object.MakeTransform();
    item.flags.visible = !IsHidden(object) && !(object.Kind() == Kind::Furniture && object.mode == 2);  // porous: drawn after the smoke
}

bool BuildingScene::IsHidden(const Object& object) const { return storeyOf(object.position) > m_topStorey; }

int BuildingScene::CountKind(Kind kind) const {
    return static_cast<int>(std::count_if(m_objects.begin(), m_objects.end(), [kind](const auto& o) { return o->Kind() == kind; }));
}

int BuildingScene::SourceNumber(int index) const {
    return static_cast<int>(std::count_if(m_objects.begin(), m_objects.begin() + index,
                                          [](const auto& o) { return o->Kind() == Kind::Source; }));
}

bool BuildingScene::AnySourceEmitting() const {
    return std::any_of(m_objects.begin(), m_objects.end(), [](const auto& o) {
        return o->Kind() == Kind::Source && o->source.enabled && o->source.radius > 0.0f;
    });
}

// Keeps the object inside the outer walls and between the floor and the ceiling of the storey it is on.
void BuildingScene::ClampToStorey(Object& object) const {
    Vec3 fromV, toV;
    buildingInside(storeyOf(object.position), fromV, toV);
    const glm::vec3 from = vec(fromV), to = vec(toV);
    glm::vec3 lo, hi;
    object.WorldBounds(lo, hi);
    for (int axis = 0; axis < 3; ++axis) {
        if (lo[axis] < from[axis]) object.position[axis] += from[axis] - lo[axis];
        else if (hi[axis] > to[axis]) object.position[axis] -= std::min(hi[axis] - to[axis], lo[axis] - from[axis]);
    }
}

// Two metres in front of the camera, on the floor of its storey. From outside: where the view meets that floor.
glm::vec3 BuildingScene::InFrontOfCamera() {
    const glm::vec2 display{ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y};
    if (display.x <= 0.0f) return m_newPosition;
    const smokeviz::Ray ray = smokeviz::RayThroughPixel(GetCamera().GetViewProjection(), 0.5f * display, display);
    Vec3 fromV, toV;
    buildingInside(0, fromV, toV);
    const glm::vec3 eye = GetCamera().GetPosition();
    const bool      in  = eye.x > fromV.x && eye.x < toV.x && eye.z > fromV.z && eye.z < toV.z && eye.y < 2.0f * kStorey;
    const float     floor = kStorey * static_cast<float>(in ? storeyOf(eye) : m_newStorey);
    glm::vec3 place = eye + 2.0f * glm::normalize(glm::vec3(ray.direction.x, 0.0f, ray.direction.z) + glm::vec3(1e-6f, 0, 0));
    if (!in) smokeviz::RayHorizontalPlane(ray, floor, place);
    return {std::clamp(place.x, fromV.x, toV.x), floor, std::clamp(place.z, fromV.z, toV.z)};
}

// ─── Fans ────────────────────────────────────────────────────────────────────

void BuildingScene::AimFan(Object& fan, const glm::vec3& at) {
    const glm::vec3 to = at - fan.position;
    fan.yawDegrees   = glm::degrees(std::atan2(-to.z, to.x));  // yaw turns +x towards -z
    fan.pitchDegrees = std::clamp(glm::degrees(std::atan2(to.y - kFanFace.y, glm::length(glm::vec2(to.x, to.z)))), -60.0f, 60.0f);
    ClampToStorey(fan);
    SyncRenderItem(fan);
    if (fan.fan.solid) m_restDirty = true;
}

void BuildingScene::AimFanAtDoor(Object& fan) {
    const Opening* best = nullptr;
    float          bestDistance = 1e30f;
    for (const Opening& door : buildingDoorways()) {
        const float d = glm::length(glm::vec2(door.centre.x - fan.position.x, door.centre.z - fan.position.z));
        if (door.storey != storeyOf(fan.position) || d >= bestDistance) continue;
        bestDistance = d;
        best         = &door;
    }
    if (best) AimFan(fan, vec(best->centre));
}

// The room that is looked at, or the one with the first source when the view is of no room: its door and the windows of its
// storey open, and the first fan goes to the corridor and blows clean air through the door. A fan inside the room only
// stirs the smoke (GPU-014). The sources stay as they are.
void BuildingScene::AirRoom() {
    const auto isRoomDoor = [](const Opening& door) { return std::abs(door.centre.z) > 0.5f && !(door.centre.x == 0.0f && door.centre.z > 0.0f); };
    glm::vec3 target = GetCamera().GetPosition();
    const bool inside = std::abs(target.x) < 11.0f && std::abs(target.z) < 8.6f && std::abs(target.z) > 1.4f && target.y < 2.0f * kStorey &&
                        !(std::abs(target.x) < 3.6f && target.z > 0.0f);  // not the stairs
    if (!inside)
        for (const auto& o : m_objects)
            if (o->Kind() == Kind::Source && o->source.enabled) {
                target = o->position;
                break;
            }
    const Opening* best = nullptr;
    float          bestDistance = 1e30f;
    for (const Opening& door : buildingDoorways()) {
        const float d = glm::length(glm::vec2(door.centre.x - target.x, door.centre.z - target.z));
        if (!isRoomDoor(door) || door.storey != storeyOf(target) || door.centre.z * target.z < 0.0f || d >= bestDistance) continue;
        bestDistance = d;
        best         = &door;
    }
    if (best == nullptr) return;
    for (std::size_t n = 0; n < m_doorStates.size(); ++n) {
        const Door& door = buildingDoors()[n];
        if (door.storey == best->storey && door.closed.lo.x <= best->centre.x && best->centre.x <= door.closed.hi.x &&
            door.closed.lo.z * best->centre.z > 0.0f)
            m_doorStates[n].goal = 1.0f;
    }
    m_building.windowsOpen[static_cast<std::size_t>(best->storey)] = true;
    m_fixedDirty = true;

    Object* fan = nullptr;
    for (auto& o : m_objects)
        if (o->Kind() == Kind::Fan && fan == nullptr) fan = o.get();
    if (fan == nullptr) fan = AddObjectOfKind(Kind::Fan, std::string(SMOKE_ASSET_DIR) + "/house/fan.obj", "Ventilator", {});
    if (fan == nullptr) return;
    m_moving    = -1;
    m_dragging  = false;
    m_restDirty = true;
    const float side = best->centre.z < 0.0f ? -1.0f : 1.0f;
    fan->position    = {best->centre.x, kStorey * static_cast<float>(best->storey), 0.2f * side};
    AimFan(*fan, {best->centre.x, fan->position.y + kFanFace.y, 8.0f * side});  // level, straight through the door
    fan->fan.enabled = true;
    fan->fan.radius  = 1.0f;  // the values that were measured
    fan->fan.speed   = 6.0f;
    fan->fan.reach   = 6.0f;
}

void BuildingScene::AimFanAtWindow(Object& fan) {
    const std::vector<Window>& windows = buildingWindows();
    int   best = -1;
    float bestDistance = 1e30f;
    for (std::size_t w = 0; w < windows.size(); ++w) {
        const glm::vec3 centre = 0.5f * (vec(windows[w].lo) + vec(windows[w].hi));
        const float     d = glm::length(glm::vec2(centre.x - fan.position.x, centre.z - fan.position.z));
        if (roomOf(centre) != roomOf(fan.position) || d >= bestDistance) continue;
        bestDistance = d;
        best         = static_cast<int>(w);
    }
    if (best < 0) {
        m_message = "U ovoj prostoriji nema prozora.";
        return;
    }
    m_window = best;
    m_reading = m_readingPeak = {};
    const Window& w = windows[static_cast<std::size_t>(best)];
    AimFan(fan, 0.5f * (vec(w.lo) + vec(w.hi)));
}

// Metres to box coordinates and cells per second (HouseScene::SyncSolverParams).
void BuildingScene::SyncSolverParams() {
    smoke::SmokeParams& p = m_solver->params();
    const glm::vec3     boxMin = vec(kBuildingBoxMin), boxSize = vec(kBuildingBoxSize);
    std::size_t         sources = 0, fans = 0;
    p.source.radius = 0.0f;
    for (const auto& object : m_objects) {
        if (object->Kind() == Kind::Source && sources < static_cast<std::size_t>(smoke::kMaxSources)) {
            const glm::vec3    at = (object->position - boxMin) / boxSize;
            smoke::SmokeSource s;
            s.x = at.x;
            s.y = at.y;
            s.z = at.z;
            s.radius          = object->source.enabled ? object->source.radius / boxSize.x : 0.0f;
            s.softEdge        = object->source.softEdge;
            s.densityRate     = object->source.densityRate;
            s.temperatureRate = object->source.temperatureRate;
            (sources == 0 ? p.source : p.extraSources[sources - 1]) = s;
            ++sources;
        } else if (object->Kind() == Kind::Fan && fans < static_cast<std::size_t>(smoke::kMaxFans)) {
            const glm::vec3 at = (object->LocalToWorld(kFanFace) - boxMin) / boxSize;
            const glm::vec3 to = object->DirectionToWorld({1.0f, 0.0f, 0.0f});
            smoke::SmokeFan f;
            f.x = at.x;
            f.y = at.y;
            f.z = at.z;
            f.dirX = to.x;
            f.dirY = to.y;
            f.dirZ = to.z;
            f.radius          = object->fan.radius / boxSize.x;
            f.reach           = object->fan.reach / boxSize.x;
            f.spread          = object->fan.spread;
            f.speed           = object->fan.enabled ? object->fan.speed / CellSize() : 0.0f;
            f.response        = object->fan.response;
            f.blockedBySolids = true;
            p.fans[fans++]    = f;
        }
    }
    p.extraSourceCount = std::max(0, static_cast<int>(sources) - 1);
    p.fanCount         = static_cast<int>(fans);
    // D25: when no source emits any more and a window is open, the smoke that is left fades.
    const bool open = m_building.windowsOpen[0] || m_building.windowsOpen[1];
    p.fadeRate  = open && !AnySourceEmitting() ? m_fadeRate : 0.0f;
    p.fadeFloor = 0.001f;
}

// ─── Obstacles ───────────────────────────────────────────────────────────────

void BuildingScene::VoxelizeObject(const Object& object, bool moving, smoke::ObstacleGrid& grid) const {
    if (!isObstacle(object)) return;
    smoke::VoxelizeOptions options;
    options.moving = moving;
    if (object.Kind() == Kind::Furniture) {
        options.mode = object.mode == 2   ? smoke::ObstacleMode::Porous
                       : object.mode == 1 ? smoke::ObstacleMode::Shell
                                          : smoke::ObstacleMode::Solid;
        if (options.mode == smoke::ObstacleMode::Shell) options.shellHalfThickness = 1.0f;  // OBSTACLES.md, section 5
    }
    smoke::voxelize(object.BoxMesh(vec(kBuildingBoxMin), vec(kBuildingBoxSize)), options, grid);
}

// The building and every object at rest.
void BuildingScene::RebuildRest() {
    if (m_fixedDirty) buildingObstacles(m_building, m_solver->gridSize(), m_fixed, false);
    m_rest = m_fixed;
    for (int n = 0; n < static_cast<int>(m_objects.size()); ++n)
        if (n != m_moving) VoxelizeObject(*m_objects[static_cast<std::size_t>(n)], false, m_rest);
    m_rest.porousDrag          = m_porousDrag;
    m_rest.porousDensityFilter = m_porousFilter;
    m_fixedDirty = m_restDirty = false;
}

bool BuildingScene::DoorsWaiting() const {
    return std::any_of(m_doorStates.begin(), m_doorStates.end(), [](const DoorState& d) { return d.open != d.goal; });
}

// The obstacles of the next step. D23: a dragged object goes towards the mouse at a limited speed, and its velocity is
// its real displacement divided by dt, so it pushes the smoke instead of jumping over it.
void BuildingScene::UpdateObstacles() {
    const auto  start = std::chrono::steady_clock::now();
    const float dt    = m_solver->params().dt;
    glm::vec3   delta{0.0f};
    if (m_moving >= 0) {
        Object& object = *m_objects[static_cast<std::size_t>(m_moving)];
        delta = m_moveTarget - object.position;
        const float length = glm::length(delta), limit = m_moveSpeedLimit * dt;
        if (length > limit) delta *= limit / length;
        if (length < 1e-4f) {
            delta = glm::vec3(0.0f);
            if (!m_dragging) {  // arrived: from now on it is one of the objects at rest
                m_moving    = -1;
                m_restDirty = true;
            }
        }
        object.position += delta;
        SyncRenderItem(object);
    }
    if (m_restDirty || m_fixedDirty) RebuildRest();

    smoke::ObstacleGrid grid = m_rest;
    Vec3 doorVelocity;
    if (m_moving < 0) doorVelocity = moveBuildingDoors(m_doorStates, dt);
    else for (DoorState& door : m_doorStates) door.moving = false;
    addBuildingDoors(m_doorStates, m_doorsLeak, doorVelocity, grid);
    if (m_moving >= 0) {
        for (int axis = 0; axis < 3; ++axis) grid.bodyVelocity[axis] = delta[axis] / (dt * CellSize());
        VoxelizeObject(*m_objects[static_cast<std::size_t>(m_moving)], delta != glm::vec3(0.0f), grid);
    }
    m_solver->setObstacles(grid);
    m_inMotion = doorVelocity.x != 0.0f || doorVelocity.z != 0.0f || delta != glm::vec3(0.0f);

    for (std::size_t n = 0; n < m_doors.size(); ++n) {
        const Door& door = buildingDoors()[n];
        glm::vec3   by{0.0f};
        by[door.axis] = door.travel * m_doorStates[n].open;
        for (std::size_t p = 0; p < 3; ++p) GetObject(m_doors[n][p].item).transform.SetTranslation(by);  // not the casing
    }
    m_obstacleMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// ─── Mouse and keys ──────────────────────────────────────────────────────────

// Left button: choose the nearest object under the mouse and drag it over the floor. R turns it by 90 degrees, Delete
// removes it, Escape lets it go. The button is read from GLFW, see mouseOverPanel().
void BuildingScene::HandleMouse(IInputProvider& input) {
    const ImGuiIO&  io = ImGui::GetIO();
    const glm::vec2 mouse{io.MousePos.x, io.MousePos.y}, display{io.DisplaySize.x, io.DisplaySize.y};
    GLFWwindow*     window = glfwGetCurrentContext();
    if (window == nullptr || display.x <= 0.0f || display.y <= 0.0f) return;
    const bool looking = input.IsMouseCaptured() || glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    Pointer(mouse, glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS, looking || mouseOverPanel());
    HandleKeys(input);
}

// blocked: a press here is not meant for the scene. mouse is in window pixels.
void BuildingScene::Pointer(const glm::vec2& mouse, bool down, bool blocked) {
    const glm::vec2 display{ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y};
    const bool      press = down && !m_leftWasDown;
    m_leftWasDown         = down;
    const auto ray        = [&] { return smokeviz::RayThroughPixel(GetCamera().GetViewProjection(), mouse, display); };
    glm::vec3  hit;

    if (press && !blocked) {
        const smokeviz::Ray r = ray();
        float bestDistance = 1e30f;
        m_selected = -1;
        for (int n = 0; n < static_cast<int>(m_objects.size()); ++n) {
            if (IsHidden(*m_objects[static_cast<std::size_t>(n)])) continue;
            glm::vec3 lo, hi;
            m_objects[static_cast<std::size_t>(n)]->WorldBounds(lo, hi);
            const float t = smokeviz::RayBoxDistance(r, lo, hi);
            if (t < 0.0f || t >= bestDistance) continue;
            bestDistance = t;
            m_selected   = n;
        }
        if (m_selected >= 0) {
            // The plane goes through the point that was grabbed: with the floor instead, an object seen from the side at
            // eye height would jump away.
            m_dragHeight = r.origin.y + bestDistance * r.direction.y;
            if (smokeviz::RayHorizontalPlane(r, m_dragHeight, hit)) {
                const glm::vec3 at = m_objects[static_cast<std::size_t>(m_selected)]->position;
                m_dragOffset = {at.x - hit.x, at.z - hit.z};
                m_dragging   = true;
            }
        }
    }
    if (m_dragging && !down) m_dragging = false;
    if (m_dragging && m_selected >= 0 && smokeviz::RayHorizontalPlane(ray(), m_dragHeight, hit)) {
        Object&         object = *m_objects[static_cast<std::size_t>(m_selected)];
        const glm::vec3 before = object.position;
        object.position.x = hit.x + m_dragOffset.x;
        object.position.z = hit.z + m_dragOffset.y;
        ClampToStorey(object);
        if (isObstacle(object) && !m_state.paused && m_state.enabled) {
            const glm::vec3 target = object.position;
            object.position        = before;
            if (m_moving != m_selected && target != before) {
                m_moving    = m_selected;
                m_restDirty = true;
            }
            m_moveTarget = target;
        } else if (object.position != before) {
            SyncRenderItem(object);
            if (m_moving == m_selected) m_moveTarget = object.position;
            if (isObstacle(object)) m_restDirty = true;
        }
    }
}

// Page Up / Page Down: the previous / next room. The rest is for the selected object.
void BuildingScene::HandleKeys(IInputProvider& input) {
    if (input.ShouldBlockKeyboard()) return;
    if (input.IsKeyPressed(GLFW_KEY_PAGE_DOWN)) SetView(m_place + 1);
    if (input.IsKeyPressed(GLFW_KEY_PAGE_UP)) SetView(m_place - 1);
    if (m_selected < 0) return;
    Object& object = *m_objects[static_cast<std::size_t>(m_selected)];
    if (input.IsKeyPressed(GLFW_KEY_R) && object.Kind() != Kind::Source) {
        object.yawDegrees = std::remainder(object.yawDegrees + 90.0f, 360.0f);
        ClampToStorey(object);
        SyncRenderItem(object);
        if (isObstacle(object)) m_restDirty = true;
    }
    if (input.IsKeyPressed(GLFW_KEY_DELETE)) RemoveObject(m_selected);
    else if (input.IsKeyPressed(GLFW_KEY_ESCAPE)) m_selected = -1;
}

// ─── Unattended checks ───────────────────────────────────────────────────────

// SMOKE_BUILDING_DRAG: a mouse that presses on the object, moves sideways for 60 frames and lets go.
void BuildingScene::DemoDrag() {
    const glm::vec2 display{ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y};
    if (m_frame < m_demoDrag || m_demoObject < 0 || m_demoObject >= static_cast<int>(m_objects.size())) return;
    const Object& object = *m_objects[static_cast<std::size_t>(m_demoObject)];
    if (m_frame == m_demoDrag) {
        glm::vec3 lo, hi;
        object.WorldBounds(lo, hi);
        const glm::vec4 clip = GetCamera().GetViewProjection() * glm::vec4(0.5f * (lo + hi), 1.0f);
        m_demoMouse = {(0.5f + 0.5f * clip.x / clip.w) * display.x, (0.5f - 0.5f * clip.y / clip.w) * display.y};
    }
    const int   frame = m_frame - m_demoDrag;
    const float part  = std::min(static_cast<float>(frame) / 60.0f, 1.0f);
    Pointer(m_demoMouse + glm::vec2(part * m_demoPixels, 0.0f), frame <= 60, false);
    if (frame % 20 == 0 && frame <= 120)
        spdlog::info("[BuildingScene] drag, frame {}: selected {}, moving {}, {} at ({:.2f}, {:.2f}, {:.2f})", frame, m_selected,
                     m_moving, object.Name(), object.position.x, object.position.y, object.position.z);
}

// SMOKE_BUILDING_EDIT: what the buttons of the panel do, and what the solver is given.
void BuildingScene::CheckEditing() {
    const std::string house = std::string(SMOKE_ASSET_DIR) + "/house/";
    const auto expect = [](bool ok, const char* what) {
        if (ok) spdlog::info("[BuildingScene] edit check OK: {}", what);
        else spdlog::error("[BuildingScene] edit check FAILED: {}", what);
    };
    const smoke::SmokeParams& p = m_solver->params();
    const auto last  = [&]() -> Object& { return *m_objects.back(); };
    const auto solid = [&] {
        m_restDirty = true;
        UpdateObstacles();
        return m_rest.count(smoke::CellType::Solid);
    };
    const std::size_t before  = m_objects.size(), cells = solid();
    const auto        colours = smoke::gpuSceneSettings().colours.rgb;

    while (AddObjectOfKind(Kind::Source, house + "source_marker.obj", "Izvor", {0.0f, 0.3f, 0.0f})) {}
    SyncSolverParams();
    expect(CountKind(Kind::Source) == smoke::kMaxSources && p.extraSourceCount == smoke::kMaxSources - 1, "sources up to the limit");
    const float x = p.extraSources[static_cast<std::size_t>(smoke::kMaxSources - 2)].x;
    last().position.x += 2.4f;
    SyncSolverParams();
    expect(std::abs(p.extraSources[static_cast<std::size_t>(smoke::kMaxSources - 2)].x - x - 0.1f) < 1e-4f, "a moved source moves in the solver");
    while (AddObjectOfKind(Kind::Fan, house + "fan.obj", "Ventilator", {0.0f, 0.0f, 0.0f})) {}
    AimFanAtDoor(last());
    SyncSolverParams();
    expect(p.fanCount == smoke::kMaxFans && std::abs(p.fans[static_cast<std::size_t>(smoke::kMaxFans - 1)].dirZ) > 0.9f, "fans up to the limit, aimed at a door");
    expect(solid() > cells, "fans are obstacles");
    const float rim = m_rimBoost;
    m_rimBoost      = 2.0f;
    Step();
    expect(smoke::gpuSceneSettings().fanJet.rimBoost == 2.0f, "the strength of the rim is given to the solver");
    m_rimBoost = rim;
    for (auto& o : m_objects) o->fan.solid = false;
    expect(solid() < cells, "sources and fans without a solid body are none");
    for (auto& o : m_objects) o->fan.solid = true;
    AddObjectOfKind(Kind::Furniture, house + "wardrobe.obj", "Ormar", {-1.0f, kStorey, 0.0f});
    const std::size_t with = solid();
    last().mode = 2;
    expect(solid() < with && m_rest.count(smoke::CellType::Porous) > 0, "porous furniture");
    const auto windows = m_building.windowsOpen;
    for (DoorState& door : m_doorStates) door.goal = 0.0f;
    SetView(3);  // the kitchen
    Object* fan = nullptr;
    for (const auto& o : m_objects)
        if (o->Kind() == Kind::Fan && fan == nullptr) fan = o.get();
    const glm::vec3 place = fan->position;
    const float     yaw = fan->yawDegrees, pitch = fan->pitchDegrees;
    const auto      jet = fan->fan;
    AirRoom();
    const auto opened = std::count_if(m_doorStates.begin(), m_doorStates.end(), [](const DoorState& d) { return d.goal == 1.0f; });
    expect(m_building.windowsOpen[0] && opened == 1 && m_doorStates[0].goal == 1.0f && std::abs(fan->position.x + 7.2f) < 0.01f &&
               std::abs(std::abs(fan->yawDegrees) - 90.0f) < 1.0f, "airing the kitchen opens its door and windows and moves the fan");
    fan->position          = place;
    fan->yawDegrees        = yaw;
    fan->pitchDegrees      = pitch;
    fan->fan               = jet;
    SyncRenderItem(*fan);
    m_building.windowsOpen = windows;
    m_fixedDirty           = true;
    for (DoorState& door : m_doorStates) door.goal = 1.0f;
    while (m_objects.size() > before) RemoveObject(static_cast<int>(m_objects.size()) - 1);
    SyncSolverParams();
    expect(solid() == cells && p.extraSourceCount == 2 && p.fanCount == 2, "everything added is removed again");
    const Ventilation air = m_building.ventilation;
    const auto        solidWith = [&](Damper damper, bool tripped) {
        m_building.ventilation.on      = true;
        m_building.ventilation.outside = false;
        m_building.ventilation.damper  = damper;
        m_building.ventilation.tripped = tripped;
        m_fixedDirty                   = true;
        return solid();
    };
    const auto openDampers = solidWith(Damper::Automatic, false);
    expect(solidWith(Damper::Closed, false) > openDampers && solidWith(Damper::Automatic, true) > openDampers && solidWith(Damper::Open, true) == openDampers,
           "the dampers of the ducts close and open");
    m_building.ventilation = air;
    m_fixedDirty           = true;
    solid();
    int first = 0;
    while (m_objects[static_cast<std::size_t>(first)]->Kind() != Kind::Source) ++first;
    RemoveObject(first);
    auto& now = smoke::gpuSceneSettings().colours.rgb;
    SyncSolverParams();
    expect(p.extraSourceCount == 1 && now[0] != colours[0], "the first source can be removed, the others keep their colours");
    m_selected = -1;
}
