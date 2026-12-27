#pragma once

#include "Building.h"

#include "scene/Scene.h"
#include "smoke/Obstacles.h"
#include "smokeviz/BoxOutline.h"
#include "smokeviz/SceneObject.h"
#include "smokeviz/SmokeUI.h"
#include "smokeviz/Texture3D.h"
#include "smokeviz/VolumeRaymarchPass.h"

#include <glm/glm.hpp>

#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class Material;
class MaterialInstance;
class Mesh;
class ShaderProgram;

namespace smoke {
class SmokeSolver;
}

/// The building scene (D31), only in the GPU version: scenes/Building.h drawn with the parts of Integration/ (volume
/// ray marching, outlines, furniture and fan models) and simulated by GpuSolver through the stand-in smoke::SmokeSolver.
///
/// D33: everything that the house scene can do (HouseScene, D22 to D25) works here too: furniture, sources and fans are
/// objects that are added, removed, dragged with the mouse and edited in the panel, which the Smoke button of the menu
/// opens. HouseScene itself is a part of the CPU version and knows only its own house, so that code is adapted here.
///
///   BuildingScene.cpp    set-up, simulation step, drawing
///   BuildingObjects.cpp  the objects: adding, moving with the mouse, obstacles, aiming fans
///   BuildingSceneUI.cpp  the panel
class BuildingScene : public Scene {
public:
    BuildingScene();
    ~BuildingScene() override;

    bool Setup();
    void OnUpdate(float deltaTime, IInputProvider& input) override;
    void OnPostRender() override;
    void OnImGuiRender() override {}
    void OnGlobalSmokeUI(bool visible) override;

private:
    using Object = smokeviz::SceneObject;
    using Kind   = smokeviz::SceneObjectKind;
    /// A place to look from: name in the panel, key for SMOKE_BUILDING_VIEW, storey (-1 = outside), camera in metres, degrees.
    struct Place {
        const char *name, *key;
        int         storey;
        glm::vec3   eye;
        float       yaw, pitch;
    };
    static const std::vector<Place>& Places();

    // ── Set-up ──
    void LoadMeshes();
    void PlaceDefaultLayout();
    void ReadDemoSettings();
    void SetView(int place);  ///< index into Places(), wraps around
    void SetWindowView();
    void SetWallsTransparent(bool transparent);
    void UpdateVisible();
    bool IsHidden(const Object& object) const;  ///< on a storey that the view from above leaves out

    // ── Objects ──
    Object* AddObjectOfKind(Kind kind, const std::string& path, const std::string& name, const glm::vec3& position);
    void    RemoveObject(int index);
    void    SyncRenderItem(Object& object);
    int     CountKind(Kind kind) const;
    int     SourceNumber(int index) const;  ///< 0 for the first source; its place in SmokeParams and SourceColours
    bool    AnySourceEmitting() const;
    void    HandleMouse(IInputProvider& input);
    void    HandleKeys(IInputProvider& input);
    void    Pointer(const glm::vec2& mouse, bool down, bool blocked);
    void    ClampToStorey(Object& object) const;
    void    AimFan(Object& fan, const glm::vec3& at);
    void    AimFanAtDoor(Object& fan);
    void    AimFanAtWindow(Object& fan);
    void AirRoom();  ///< the button "Provjetri sobu"
    glm::vec3 InFrontOfCamera();

    void DemoDrag();
    void CheckEditing();

    // ── Simulation ──
    void  ApplyResolution(int choice);
    void  RebuildRest();
    void  VoxelizeObject(const Object& object, bool moving, smoke::ObstacleGrid& grid) const;
    void  UpdateObstacles();
    bool  DoorsWaiting() const;  ///< a door is not yet where it should be
    void  SyncSolverParams();
    void  Step();
    void  AdvanceFrame(float deltaTime);  ///< the simulated time of this picture
    void  Reset();
    void  MeasureWindow();
    void  RebuildDucts();  ///< the picture of the ducts, after a grille has changed
    void  LogZones() const;
    void  StartDuctDemo();   ///< the button "Demo": fire, air going round, the dampers close, exhaust
    void  AdvanceDuctDemo(); ///< after every step
    void  StopDuctDemo(const char* message);
    float CellSize() const;

    // ── Drawing ──
    void DrawOverlays();

    // ── Panel ──
    void DrawPanel();
    void DrawPlaces();
    void DrawBuildingTab();
    void DrawDoors();
    void DrawVentilation();
    void DrawDuctReading(const char* name, std::size_t number) const;  ///< flow and pressure of the fan; number: in buildingDuctAir()
    void DrawFurnitureTab();
    void DrawSourcesTab();
    void DrawSpeed();
    void DrawFansTab();
    void DrawSelected();
    void DrawNewPlace();
    glm::vec3 NewPlace();

    std::unique_ptr<smoke::SmokeSolver> m_solver;
    smoke::scenes::BuildingState        m_building;  // windows; its door is only for the measuring programs
    std::vector<smoke::scenes::DoorState> m_doorStates;
    // False only while there can be no smoke: from a reset until the first source emits. The drawing is skipped then. It depends on
    // the settings of the sources alone, so nothing is read back from the GPU; smoke that has faded away is still drawn.
    bool                                m_smokePossible = false, m_drawAlways = false;  // SMOKE_BUILDING_DRAW_ALWAYS
    std::vector<float>                  m_fuseCelsius;  // of the two ducts; empty until the first reading
    std::vector<float>                  m_ductFlows;    // m^3/s, GpuSolver::ductFlows()
    float                               m_ductFanAngle = 0.0f;  // radians, only for the picture
    enum class DuctDemo { Off, Round, Closed, Exhaust };
    DuctDemo                            m_ductDemo = DuctDemo::Off;
    float                               m_demoTime = 0.0f, m_demoHeat = 0.0f;  // simulated s in this part; the heat of the fire before it
    bool                                m_startDemo = false;  // SMOKE_BUILDING_DEMO
    bool                                m_doorsLeak = true;
    float                               m_doorGap   = 1.0f;  // cm, all around a closed door; chosen, not measured

    // Obstacles, from what changes least to what changes most: the building, + the objects at rest, + the doors and
    // the dragged object. ObstacleGrid has one velocity, so while an object is dragged the doors wait.
    smoke::ObstacleGrid m_fixed, m_rest;
    bool                m_fixedDirty = true, m_restDirty = true, m_inMotion = false;
    double              m_obstacleMs = 0.0;
    float               m_porousDrag = 20.0f, m_porousFilter = 0.0f;
    // Simulated seconds per real second. There are 30 steps per second at every frame rate (D39, AdvanceFrame), so the
    // smoke looks the same on every computer. Unattended runs keep the fixed dt of buildingParams.
    float               m_timeSpeed = 1.0f, m_frameTime = 1.0f / 30.0f;  // m_frameTime: seconds, smoothed
    float               m_savedTime = 0.0f;  // simulated seconds that are not computed yet, see AdvanceFrame()
    bool                m_fixedStep = false;
    static constexpr float kFanTilt = 35.0f;  // degrees: a new fan blows into the smoke under the ceiling
    float               m_demoDt    = 0.0f;  // SMOKE_BUILDING_DT; 0 = the step of buildingParams

    std::vector<std::unique_ptr<Object>> m_objects;    // furniture, sources and fans
    std::vector<std::size_t>             m_freeItems;  // RenderItem slots of removed objects, reused
    std::string                          m_message;

    // Mouse
    int       m_selected = -1, m_moving = -1;  // m_moving: on its way to m_moveTarget, a moving obstacle (D23)
    bool      m_leftWasDown = false, m_dragging = false;
    glm::vec2 m_dragOffset{0.0f};
    float     m_dragHeight = 0.0f, m_moveSpeedLimit = 2.0f;  // m/s of simulated time
    glm::vec3 m_moveTarget{0.0f};
    float     m_rimBoost = 0.0f;  // FanJet::rimBoost of every fan (D38)

    // Drawing
    smokeviz::Texture3D          m_densityTexture;
    smokeviz::VolumeRaymarchPass m_volumePass;
    smokeviz::BoxOutline         m_outline;
    smokeviz::VolumeSettings     m_view;
    smokeviz::SmokeUiState       m_state;
    int                          m_resolution = 0;
    bool                         m_wallsTransparent = true, m_showSourceMarker = true, m_showFanReach = true;
    bool                         m_showWindowFrame = false;

    struct PartMesh {
        std::shared_ptr<Mesh>             mesh;
        std::unique_ptr<MaterialInstance> material;
        glm::vec3                         colour{1.0f};
        std::size_t                       item = 0;
    };
    std::map<std::pair<smoke::scenes::Part, int>, PartMesh> m_parts;  // part, storey (2 = roof)
    PartMesh                                m_ground;
    std::shared_ptr<Mesh>                   m_ducts[2];    // D43, drawn see-through, so that the smoke inside is visible
    std::shared_ptr<Mesh>                   m_ductBlades, m_ductHousing;  // a fan in a duct, around the origin
    std::shared_ptr<Mesh>                   m_dampersOpen, m_dampersClosed;
    PartMesh                                m_ductBars;    // the bars of the grilles; thinner than a cell, only drawn
    std::vector<std::array<PartMesh, 4>>    m_doors;  // as buildingDoors(): frame, panels, metal, casing
    int                                     m_topStorey = 2;  // nothing above it is drawn: 0 or 1 in a view from above
    std::shared_ptr<Mesh>                   m_glass[2];  // per storey
    std::shared_ptr<ShaderProgram>          m_meshShader;
    std::shared_ptr<Material>               m_baseMaterial;
    std::unique_ptr<ShaderProgram>          m_overlayShader;
    std::vector<std::pair<std::string, std::unique_ptr<MaterialInstance>>> m_modelMaterials;  // by file name
    std::unique_ptr<MaterialInstance>       m_otherMaterial;

    // Panel
    int       m_place = 0;  ///< the last place that was chosen
    int       m_modelChoice = 0, m_newStorey = 0;
    bool      m_newAtCamera = true;
    glm::vec3 m_newPosition{0.0f};
    char      m_objPath[512] = "";
    float     m_fadeRate = 0.05f;  // D25, as in the house

    // D25: mean density in the room, in the opening and outside. Reading it copies the density to the CPU, so it is off
    // until the user asks for it, and then done every tenth step.
    struct WindowReading {
        float inside = 0.0f, opening = 0.0f, outside = 0.0f;
    };
    int           m_window = 0;
    bool          m_measureWindow = false;
    WindowReading m_reading, m_readingPeak;

    // Unattended checks
    int  m_frame = 0, m_demoDoor = 0, m_demoDrag = 0, m_demoObject = 0;
    bool                m_demoFine  = false; // SMOKE_BUILDING_FINE
    int                 m_demoAir   = 0;     // SMOKE_BUILDING_AIR
    float     m_demoPixels = 200.0f;
    glm::vec2 m_demoMouse{0.0f};
    bool m_logZones = false;
    std::string m_forcedTab;  // the panel is open with this tab
    int  m_screenshotCountdown = 0, m_screenshotIndex = 0;

    glm::vec3 m_lightDirection{-0.35f, -1.0f, 0.45f}, m_lightColor{1.0f, 0.96f, 0.90f};
    glm::vec3 m_cameraAnchor{0.0f};
};
