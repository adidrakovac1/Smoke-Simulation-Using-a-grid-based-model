// smoke_gpu_viz (G4, GPU/README.md): the house scene (D22) and the smoke scene of the CPU visualization, with the
// smoke computed on the GPU. Those scenes are the files of Integration/, unchanged. The third, a fire in a two-storey
// building (D31, BuildingScene), exists only here; the program starts with it.
//
// Keys: 1 = house, 2 = smoke scene, 3 = building; the rest is as in the CPU version (Integration/README.md).
//
// The Smoke button of the menu opens the panel of the scene, as in the CPU version, and with it the GPU windows:
//
// The window "GPU postavke" chooses the pressure solver (multigrid, D30, or the one from the scene's own panel) and how
// the smoke is drawn (D34).
//
// The window "Izvori i boje dima": own colour for the smoke of every source, and the shape of the sources (D32). The building has them in its own panel.
//
// Unattended check, as in the Renderer's TestApp:
//   SMOKE_SCENE_SHOT_FILE=out.png [SMOKE_SCENE_SHOT_INDEX=0|1|2] [SMOKE_SCENE_SHOT_FRAMES=90]
//   [SMOKE_GPU_PRESSURE=scena|multigrid]  (the same start for every scene)
//   [SMOKE_GPU_CYCLES=2]                  (V-cycles per step)
//   [SMOKE_GPU_COLOURS=1]                 (every source its own colour)
//   [SMOKE_GPU_HALF=0|1] [SMOKE_GPU_LIGHT=0|1|2]   (SmokeDrawing)
//   [SMOKE_GPU_MEASURE=rounds]            (then times the ways of drawing, see measureDrawing)
// draws that many frames, saves a picture of the window, prints the mean frame time and exits.

#include "BuildingScene.h"

#include "app/Application.h"
#include "smoke/SmokeSolver.h"
#include "smokeviz/HouseScene.h"
#include "smokeviz/Screenshot.h"
#include "smokeviz/SmokeScene.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>
#include <type_traits>
#include <vector>

namespace {

void drawGpuPanel(smoke::GpuSceneSettings& all) {
    smoke::gpu::PressureSettings& s = all.pressure;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 100.0f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 1.0f));
    ImGui::Begin("GPU postavke", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::SeparatorText("Pritisak");
    int method = s.method == smoke::gpu::PressureMethod::Multigrid ? 1 : 0;
    ImGui::RadioButton("Multigrid", &method, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Iz panela scene (Jacobi / red-black)", &method, 0);
    s.method = method == 1 ? smoke::gpu::PressureMethod::Multigrid : smoke::gpu::PressureMethod::FromParams;
    if (method == 1) {
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderInt("V-ciklusa po koraku", &s.cycles, 1, 6);
    }
    ImGui::SeparatorText("Crtanje dima (ne mijenja simulaciju)");
    ImGui::Checkbox("Pola rezolucije", &all.drawing.halfSize);
    ImGui::SameLine();
    bool light = all.drawing.lightCells > 0;
    if (ImGui::Checkbox("Svjetlo po celiji", &light)) all.drawing.lightCells = light ? smoke::SmokeDrawing{}.lightCells : 0;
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
        drawGpuPanel(settings_);
        if constexpr (!std::is_same_v<SceneType, BuildingScene>) drawColourPanel(settings_);
    }

    smoke::GpuSceneSettings& settings() { return settings_; }

private:
    smoke::GpuSceneSettings settings_;
};

/// Milliseconds per frame of every way of drawing, on the smoke as it is now. With "frozen" the simulation stands still, so
/// the difference is the drawing alone; otherwise every frame has its step, as in ordinary use. Every round goes through all
/// ways, so slow changes of the machine hit them equally. glFinish: the frame is over only when the GPU is.
void measureDrawing(Application& app, Scene& scene, smoke::GpuSceneSettings& settings, int rounds, const std::string& picture) {
    struct Way {
        const char*         name;
        smoke::SmokeDrawing how;
    };
    const Way ways[] = {{"base", {false, 0}},       {"half", {true, 0}},       {"light1", {false, 1}}, {"light2", {false, 2}},
                        {"half_light1", {true, 1}}, {"half_light2", {true, 2}}};
    glfwSwapInterval(0);  // no waiting for the monitor: at 75 Hz every frame shorter than 13.3 ms would measure the same
    const auto frame = [&] {
        const auto start = std::chrono::steady_clock::now();
        app.Update(scene);
        glFinish();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    for (const bool frozen : {true, false}) {
        settings.frozen = frozen;
        std::vector<std::vector<double>> times(std::size(ways));
        for (int round = -1; round < rounds; ++round)  // -1: warm-up
            for (std::size_t w = 0; w < std::size(ways); ++w) {
                settings.drawing = ways[w].how;
                frame();  // the first frame after a change allocates, and shows the previous picture
                frame();
                const double ms = frame();
                if (round >= 0) times[w].push_back(ms);
                else if (frozen) smokeviz::SaveWindowPng(picture + "." + ways[w].name + ".png");
            }
        for (std::size_t w = 0; w < std::size(ways); ++w) {
            std::vector<double>& t = times[w];
            std::sort(t.begin(), t.end());
            const std::size_t n = t.size();
            spdlog::info("[measure] {},{},{:.3f},{:.3f},{:.3f}", frozen ? "frozen" : "running", ways[w].name,
                         0.5 * (t[(n - 1) / 2] + t[n / 2]), t.front(), t.back());
        }
    }
}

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
    if (const char* half = std::getenv("SMOKE_GPU_HALF")) relaxation.drawing.halfSize = multigrid.drawing.halfSize = std::atoi(half) != 0;
    if (const char* light = std::getenv("SMOKE_GPU_LIGHT"))
        relaxation.drawing.lightCells = multigrid.drawing.lightCells = std::clamp(std::atoi(light), 0, 2);
    WithGpuPanels<smokeviz::HouseScene> house(relaxation);
    WithGpuPanels<smokeviz::SmokeScene> box(relaxation);
    std::vector<Scene*>  scenes;
    std::vector<smoke::GpuSceneSettings*> settings;  // of scenes[n]
    if (house.Setup()) { scenes.push_back(&house); settings.push_back(&house.settings()); }
    else spdlog::error("[smoke_gpu_viz] HouseScene::Setup() failed");
    if (box.Setup()) { scenes.push_back(&box); settings.push_back(&box.settings()); }
    else spdlog::error("[smoke_gpu_viz] SmokeScene::Setup() failed");
    WithGpuPanels<BuildingScene> building(multigrid);
    if (building.Setup()) { scenes.push_back(&building); settings.push_back(&building.settings()); }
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
    if (const char* rounds = std::getenv("SMOKE_GPU_MEASURE"))
        measureDrawing(app, *scenes[index], *settings[index], std::max(10, std::atoi(rounds)), shotFile);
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
