// smoke_gpu_viz (G4, GPU/README.md): the house scene (D22) and the smoke scene of the CPU visualization, with the
// smoke computed on the GPU. Those scenes are the files of Integration/, unchanged. The third, a fire in a two-storey
// building (D31, BuildingScene), exists only here; the program starts with it.
//
// Keys: 1 = house, 2 = smoke scene, 3 = building; the rest is as in the CPU version (Integration/README.md).
//
// The Smoke button of the menu opens the panel of the scene, as in the CPU version, and with it the GPU windows:
//
// The window "GPU pritisak" chooses the pressure solver (multigrid, D30, or the one from the scene's own panel).
//
// The window "Izvori i boje dima": own colour for the smoke of every source, and the shape of the sources (D32). The building has them in its own panel.
//
// Unattended check, as in the Renderer's TestApp:
//   SMOKE_SCENE_SHOT_FILE=out.png [SMOKE_SCENE_SHOT_INDEX=0|1|2] [SMOKE_SCENE_SHOT_FRAMES=90]
//   [SMOKE_GPU_PRESSURE=scena|multigrid]  (the same start for every scene)
//   [SMOKE_GPU_CYCLES=2]                  (V-cycles per step)
//   [SMOKE_GPU_COLOURS=1]                 (every source its own colour)
// draws that many frames, saves a picture of the window, prints the mean frame time and exits.

#include "BuildingScene.h"

#include "app/Application.h"
#include "smoke/SmokeSolver.h"
#include "smokeviz/HouseScene.h"
#include "smokeviz/Screenshot.h"
#include "smokeviz/SmokeScene.h"

#include <glad/glad.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <type_traits>
#include <vector>

namespace {

void drawPressurePanel(smoke::gpu::PressureSettings& s) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 100.0f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 1.0f));
    ImGui::Begin("GPU pritisak", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    int method = s.method == smoke::gpu::PressureMethod::Multigrid ? 1 : 0;
    ImGui::RadioButton("Multigrid", &method, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Iz panela scene (Jacobi / red-black)", &method, 0);
    s.method = method == 1 ? smoke::gpu::PressureMethod::Multigrid : smoke::gpu::PressureMethod::FromParams;
    if (method == 1) {
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderInt("V-ciklusa po koraku", &s.cycles, 1, 6);
    }
    ImGui::End();
}

/// The sources are numbered in the order of the scene's own panel.
void drawColourPanel(smoke::GpuSceneSettings& s) {
    ImGui::SetNextWindowPos(ImVec2(385.0f, 65.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Izvori i boje dima", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::Checkbox("Svaki izvor svoja boja", &s.colours.enabled);
    if (s.colours.enabled) {
        for (std::size_t n = 0; n < static_cast<std::size_t>(s.sourceCount); ++n) {
            const std::string label = "Izvor " + std::to_string(n + 1);
            ImGui::SetNextItemWidth(170.0f);
            ImGui::ColorEdit3(label.c_str(), s.colours.rgb[n].data());
        }
        if (ImGui::Button("Zadane boje")) s.colours.rgb = smoke::gpu::SourceColours{}.rgb;
        ImGui::TextDisabled("Nova boja vazi za dim koji tek izlazi iz izvora.");
    } else {
        ImGui::TextDisabled("Jedna boja za sav dim: \"Boja dima\" u prikazu scene.");
    }
    ImGui::Checkbox("Izvori kao kugle (kao na CPU-u)", &s.sourcesAsSpheres);
    ImGui::End();
}

/// A scene with the windows of the GPU version. Every scene keeps its own settings: the solvers read the shared
/// gpuSceneSettings(), so those of the scene that is running are put there while it works.
template <class SceneType>
class WithGpuPanels : public SceneType {
public:
    explicit WithGpuPanels(const smoke::GpuSceneSettings& start) : settings_(start) {}
    void OnUpdate(float deltaTime, IInputProvider& input) override {
        smoke::gpuSceneSettings() = settings_;
        SceneType::OnUpdate(deltaTime, input);
        settings_ = smoke::gpuSceneSettings();
    }
    void OnGlobalSmokeUI(bool visible) override {
        smoke::gpuSceneSettings() = settings_;
        SceneType::OnGlobalSmokeUI(visible);  // its "Jedan korak" makes a step too
        settings_ = smoke::gpuSceneSettings();
        if (!visible) return;
        drawPressurePanel(settings_.pressure);
        if constexpr (!std::is_same_v<SceneType, BuildingScene>) drawColourPanel(settings_);
    }

private:
    smoke::GpuSceneSettings settings_;
};

int run() {
    namespace fs = std::filesystem;
    const char* shotText = std::getenv("SMOKE_SCENE_SHOT_FILE");
    const std::string shotFile = shotText ? fs::absolute(shotText).string() : std::string();

    // The Renderer looks for its shaders and config/settings.json in the working directory.
    std::error_code ec;
    fs::current_path(SMOKE_RENDERER_DIR, ec);
    if (ec) {
        spdlog::error("[smoke_gpu_viz] cannot open {}: {}", SMOKE_RENDERER_DIR, ec.message());
        return 1;
    }

    Application app;
    if (!app.Initialize()) {
        spdlog::error("[smoke_gpu_viz] Application::Initialize() failed");
        return 1;
    }
    // House and box: red-black SOR, as in the CPU version. Building: multigrid with one cycle (GPU/README.md, section 7).
    using smoke::gpu::PressureMethod;
    smoke::GpuSceneSettings relaxation, multigrid;
    multigrid.pressure.method = PressureMethod::Multigrid;
    multigrid.pressure.cycles = 1;
    relaxation.colours.enabled = multigrid.colours.enabled = std::getenv("SMOKE_GPU_COLOURS") != nullptr;
    if (const char* pressure = std::getenv("SMOKE_GPU_PRESSURE"))
        relaxation.pressure.method = multigrid.pressure.method =
            std::string(pressure) == "scena" ? PressureMethod::FromParams : PressureMethod::Multigrid;
    if (const char* cycles = std::getenv("SMOKE_GPU_CYCLES")) 
        relaxation.pressure.cycles = multigrid.pressure.cycles = std::max(1, std::atoi(cycles));
    WithGpuPanels<smokeviz::HouseScene> house(relaxation);
    WithGpuPanels<smokeviz::SmokeScene> box(relaxation);
    std::vector<Scene*>  scenes;
    if (house.Setup()) scenes.push_back(&house);
    else spdlog::error("[smoke_gpu_viz] HouseScene::Setup() failed");
    if (box.Setup()) scenes.push_back(&box);
    else spdlog::error("[smoke_gpu_viz] SmokeScene::Setup() failed");
    WithGpuPanels<BuildingScene> building(multigrid);
    if (building.Setup()) scenes.push_back(&building);
    else spdlog::error("[smoke_gpu_viz] BuildingScene::Setup() failed");
    if (scenes.empty()) return 1;

    if (shotFile.empty()) {
        app.Run(scenes, static_cast<int>(scenes.size()) - 1);
        return 0;
    }
    const char*       indexText  = std::getenv("SMOKE_SCENE_SHOT_INDEX");
    const char*       framesText = std::getenv("SMOKE_SCENE_SHOT_FRAMES");
    const std::size_t index      = (indexText ? static_cast<std::size_t>(std::max(0, std::atoi(indexText))) : 0) % scenes.size();
    const int         frames     = framesText ? std::max(1, std::atoi(framesText)) : 90;
    const auto        start      = std::chrono::steady_clock::now();
    for (int frame = 0; frame < frames; ++frame) app.Update(*scenes[index]);
    glFinish();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    spdlog::info("[smoke_gpu_viz] {} frames, mean {:.2f} ms per frame", frames, ms / frames);
    if (const GLenum error = glGetError(); error != GL_NO_ERROR) spdlog::warn("[smoke_gpu_viz] OpenGL error 0x{:x}", error);
    if (!smokeviz::SaveWindowPng(shotFile)) {
        spdlog::error("[smoke_gpu_viz] could not save {}", shotFile);
        return 1;
    }
    return 0;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& e) {
        spdlog::error("[smoke_gpu_viz] {}", e.what());
        return 1;
    }
}
