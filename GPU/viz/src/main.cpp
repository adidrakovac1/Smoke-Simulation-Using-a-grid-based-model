// smoke_gpu_viz (G4, GPU/README.md): the house scene (D22) and the smoke scene of the CPU visualization, with the
// smoke computed on the GPU. Those scenes are the files of Integration/, unchanged. The third, a fire in a two-storey
// building (D31, BuildingScene), exists only here; the program starts with it.
//
// Keys: 1 = house, 2 = smoke scene, 3 = building; the rest is as in the CPU version (Integration/README.md).
//
// The window "GPU pritisak" chooses the pressure solver (multigrid, D30, or the one from the scene's own panel).
//
// Unattended check, as in the Renderer's TestApp:
//   SMOKE_SCENE_SHOT_FILE=out.png [SMOKE_SCENE_SHOT_INDEX=0|1|2] [SMOKE_SCENE_SHOT_FRAMES=90]
//   [SMOKE_GPU_PRESSURE=scena|multigrid]  (the same start for every scene)
//   [SMOKE_GPU_CYCLES=2]                  (V-cycles per step)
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

/// A scene with one more window. Every scene keeps its own choice of the pressure solver: the solvers read the shared
/// gpuPressureSettings(), so the choice of the scene that is running is put there before its step.
template <class SceneType>
class WithPressurePanel : public SceneType {
public:
    explicit WithPressurePanel(const smoke::gpu::PressureSettings& start) : pressure_(start) {}
    void OnUpdate(float deltaTime, IInputProvider& input) override {
        smoke::gpuPressureSettings() = pressure_;
        SceneType::OnUpdate(deltaTime, input);
    }
    void OnImGuiRender() override {
        smoke::gpuPressureSettings() = pressure_;
        SceneType::OnImGuiRender();
        drawPressurePanel(pressure_);
    }

private:
    smoke::gpu::PressureSettings pressure_;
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
    // House and box: the solver of the CPU version (red-black SOR), multigrid brings nothing visible there. Building:
    // multigrid with one cycle, because SOR loses most of the smoke at the walls (GPU/README.md, section 7).
    using smoke::gpu::PressureMethod;
    smoke::gpu::PressureSettings asOnCpu, multigrid;
    multigrid.method = PressureMethod::Multigrid;
    multigrid.cycles = 1;
    if (const char* pressure = std::getenv("SMOKE_GPU_PRESSURE"))
        asOnCpu.method = multigrid.method = std::string(pressure) == "scena" ? PressureMethod::FromParams : PressureMethod::Multigrid;
    if (const char* cycles = std::getenv("SMOKE_GPU_CYCLES")) asOnCpu.cycles = multigrid.cycles = std::max(1, std::atoi(cycles));
    WithPressurePanel<smokeviz::HouseScene> house(asOnCpu);
    WithPressurePanel<smokeviz::SmokeScene> box(asOnCpu);
    std::vector<Scene*>  scenes;
    if (house.Setup()) scenes.push_back(&house);
    else spdlog::error("[smoke_gpu_viz] HouseScene::Setup() failed");
    if (box.Setup()) scenes.push_back(&box);
    else spdlog::error("[smoke_gpu_viz] SmokeScene::Setup() failed");
    WithPressurePanel<BuildingScene> building(multigrid);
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
