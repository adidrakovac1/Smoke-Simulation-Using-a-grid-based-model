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

#include <map>
#include <memory>

class Material;
class MaterialInstance;
class Mesh;
class ShaderProgram;

namespace smoke {
class SmokeSolver;
}

/// The building scene (D31), only in the GPU version: scenes/Building.h drawn with the parts of Integration/ (volume
/// ray marching, outlines, fan model) and simulated by GpuSolver through the stand-in smoke::SmokeSolver.
class BuildingScene : public Scene {
public:
    BuildingScene();
    ~BuildingScene() override;

    bool Setup();
    void OnUpdate(float deltaTime, IInputProvider& input) override;
    void OnPostRender() override;
    void OnImGuiRender() override;

private:
    enum class View { Outside, Corridor, Stairs, Fire };

    void LoadMeshes();
    void SetView(View view);
    void SetWallsTransparent(bool transparent);
    void ReadDemoSettings();
    void UpdateObstacles();
    void Step();
    void DrawOverlays();
    void LogZones() const;

    std::unique_ptr<smoke::SmokeSolver> m_solver;
    smoke::scenes::BuildingState        m_building;
    smoke::ObstacleGrid                 m_fixed;  // everything except the door
    bool                                m_fixedDirty = true, m_doorMoving = false;
    double                              m_obstacleMs = 0.0;

    smokeviz::Texture3D          m_densityTexture;
    smokeviz::VolumeRaymarchPass m_volumePass;
    smokeviz::BoxOutline         m_outline;
    smokeviz::VolumeSettings     m_view;
    smokeviz::SmokeUiState       m_state;
    int                          m_resolution = 0;
    bool                         m_wallsTransparent = true, m_logZones = false;
    int                          m_frame = 0, m_demoDoor = 0;

    struct PartMesh {
        std::shared_ptr<Mesh>             mesh;
        std::unique_ptr<MaterialInstance> material;
        glm::vec3                         colour{1.0f};
        std::size_t                       item = 0;
    };
    std::map<smoke::scenes::Part, PartMesh> m_parts;
    PartMesh                                m_ground, m_door, m_fans[2];
    smokeviz::SceneObject                   m_fanModel;
    std::shared_ptr<Mesh>                   m_glass[2];  // per storey
    std::shared_ptr<ShaderProgram>          m_meshShader;
    std::shared_ptr<Material>               m_baseMaterial;
    std::unique_ptr<ShaderProgram>          m_overlayShader;

    glm::vec3 m_lightDirection{-0.35f, -1.0f, 0.45f}, m_lightColor{1.0f, 0.96f, 0.90f};
    glm::vec3 m_cameraAnchor{0.0f};
};
