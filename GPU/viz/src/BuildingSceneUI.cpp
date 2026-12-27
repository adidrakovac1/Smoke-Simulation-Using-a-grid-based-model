// The building scene, part 3: the panel (D33), with the same tabs as the house (Integration/src/HouseSceneUI.cpp).
// Bosnian without diacritics: the default ImGui font has no glyphs for them (D7).
#include "BuildingScene.h"

#include "smoke/SmokeSolver.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

using namespace smoke::scenes;

namespace {

constexpr const char* kCellLabels[] = {"0.100 m (240x64x192)", "0.067 m (360x96x288)"};
constexpr const char* kStoreys[]    = {"Prizemlje", "Sprat"};
constexpr const char* kModes[]      = {"Puni", "Ljuska", "Porozni"};

struct Model {
    const char *label, *file;
};
constexpr Model kModels[] = {{"Stol", "table.obj"},   {"Stolica", "chair.obj"},  {"Kauc", "sofa.obj"},
                             {"Krevet", "bed.obj"},   {"Ormar", "wardrobe.obj"}, {"Polica", "shelf.obj"},
                             {"Kuhinjski element", "kitchen_counter.obj"}};

std::string asset(const char* file) { return std::string(SMOKE_ASSET_DIR) + "/house/" + file; }

// The order of buildingWindows() is known only to scenes/Building.cpp, so the name is made from the place.
std::string windowLabel(const Window& w) {
    const float x = 0.5f * (w.lo.x + w.hi.x), dx = w.hi.x - w.lo.x, dz = w.hi.z - w.lo.z;
    const std::string storey = std::string(kStoreys[w.storey]) + ", ";
    if (dx < dz) return storey + (x < 0.0f ? "zapad" : "istok");
    return storey + (w.lo.z < 0.0f ? "jug " : "sjever ") + (x < -3.0f ? "1" : x < 3.0f ? "2" : "3");
}

} // namespace

void BuildingScene::OnGlobalSmokeUI(bool visible) {
    if (visible || !m_forcedTab.empty()) DrawPanel();
}

void BuildingScene::DrawPanel() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - 15.0f, 60.0f), ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(480.0f, 640.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Zgrada (dim)");
    ImGui::Checkbox("Dim ukljucen", &m_state.enabled);
    ImGui::SameLine();
    if (ImGui::Button(m_state.paused ? "Nastavi" : "Pauza")) m_state.paused = !m_state.paused;
    ImGui::SameLine();
    if (ImGui::Button("Jedan korak")) Step();
    ImGui::SameLine();
    if (ImGui::Button("Reset")) Reset();
    const smoke::GridSize g = m_solver->gridSize();
    ImGui::Text("Korak %lld   mreza %d x %d x %d   %.1f FPS", m_solver->stepCount(), g.nx, g.ny, g.nz, ImGui::GetIO().Framerate);
    if (ImGui::Button("Izvana")) SetView(0);
    ImGui::SameLine();
    if (ImGui::Checkbox("Prozirni zidovi", &m_wallsTransparent)) SetWallsTransparent(m_wallsTransparent);
    DrawPlaces();
    ImGui::TextDisabled("Lijevi klik: odaberi i vuci. R: okreni 90. Delete: ukloni.");
    ImGui::TextDisabled("Desni klik + WASD: kamera (Space/Ctrl gore/dolje).");
    if (!m_message.empty()) ImGui::TextWrapped("%s", m_message.c_str());

    if (ImGui::BeginTabBar("building-tabs")) {
        const auto tab = [&](const char* name, auto&& draw) {
            // Only at the start: after that the user can choose another tab.
            const bool force = m_frame < 5 && m_forcedTab == name;
            if (!ImGui::BeginTabItem(name, nullptr, force ? ImGuiTabItemFlags_SetSelected : 0)) return;
            draw();
            ImGui::EndTabItem();
        };
        tab("Zgrada", [&] { DrawBuildingTab(); });
        tab("Ventilacija", [&] { DrawVentilation(); });
        tab("Izvori", [&] { DrawSourcesTab(); });
        tab("Ventilatori", [&] { DrawFansTab(); });
        tab("Namjestaj", [&] { DrawFurnitureTab(); });
        tab("Simulacija", [&] {
            smokeviz::DrawSimulationParams(m_solver->params());
            ImGui::TextDisabled("dt je stalno 1/30 s; kraci je samo za brzinu vremena ispod 1x (tab Izvori).");
            ImGui::SliderFloat("Blijedjenje (1/s)", &m_fadeRate, 0.0f, 0.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::TextDisabled("Blijedi kad je prozor otvoren i svi izvori ugaseni.");
            ImGui::Text("Prepreke: %.1f ms pri zadnjoj promjeni", m_obstacleMs);
            smokeviz::DrawStepTimings(*m_solver, 0.0);
        });
        tab("Prikaz", [&] {
            const auto look = [&](const char* name, const glm::vec3& colour, float ambient) {
                if (!ImGui::Button(name)) return;
                m_view.smokeColor = colour;
                m_view.ambient    = ambient;
            };
            look("Svijetli dim", {0.80f, 0.80f, 0.82f}, 0.30f);
            ImGui::SameLine();
            look("Tamni dim", {0.10f, 0.10f, 0.11f}, 0.15f);
            ImGui::SameLine();
            look("Bijela para", {0.97f, 0.97f, 1.0f}, 0.45f);
            smokeviz::DrawViewSettings(m_view, &m_state.showOutline);
        });
        ImGui::EndTabBar();
    }
    DrawSelected();
    ImGui::End();
}

// One button per room, in as many lines as the width of the panel needs.
void BuildingScene::DrawPlaces() {
    if (!ImGui::CollapsingHeader("Prostorije (Page Up / Page Down)", ImGuiTreeNodeFlags_DefaultOpen)) return;
    const ImGuiStyle& style = ImGui::GetStyle();
    const float       right = ImGui::GetWindowPos().x + ImGui::GetContentRegionMax().x;
    for (int storey = 0; storey < 2; ++storey) {
        ImGui::TextUnformatted(kStoreys[storey]);
        for (std::size_t n = 0; n < Places().size(); ++n) {
            const Place& place = Places()[n];
            if (place.storey != storey) continue;
            const float width = ImGui::CalcTextSize(place.name).x + 2.0f * style.FramePadding.x;
            if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width < right) ImGui::SameLine();
            ImGui::PushID(static_cast<int>(n));
            const bool here = static_cast<int>(n) == m_place;
            if (here) ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonActive]);
            if (ImGui::SmallButton(place.name)) SetView(static_cast<int>(n));
            if (here) ImGui::PopStyleColor();
            ImGui::PopID();
        }
    }
}

void BuildingScene::DrawBuildingTab() {
    int cell = m_resolution;
    if (ImGui::Combo("Celija", &cell, kCellLabels, 2) && cell != m_resolution) ApplyResolution(cell);
    DrawDoors();
    ImGui::SeparatorText("Prozori");
    if (ImGui::Checkbox("Prozori u prizemlju otvoreni", &m_building.windowsOpen[0])) m_fixedDirty = true;
    if (ImGui::Checkbox("Prozori na spratu otvoreni", &m_building.windowsOpen[1])) m_fixedDirty = true;

    if (ImGui::Button("Provjetri sobu")) AirRoom();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Soba koju gledas, inace ona s prvim izvorom: otvori vrata i prozore na tom spratu\n"
                          "i postavi prvi ventilator u hodnik da kroz vrata gura cist zrak. Vatru ne gasi.");

    ImGui::SeparatorText("Pogled i mjerenje na prozoru");
    const std::vector<Window>& windows = buildingWindows();
    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::BeginCombo("##window", windowLabel(windows[static_cast<std::size_t>(m_window)]).c_str())) {
        for (std::size_t n = 0; n < windows.size(); ++n)
            if (ImGui::Selectable(windowLabel(windows[n]).c_str(), static_cast<int>(n) == m_window)) {
                m_window  = static_cast<int>(n);
                m_reading = m_readingPeak = {};
            }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Pogled na prozor")) SetWindowView();
    ImGui::SameLine();
    ImGui::Checkbox("Okvir", &m_showWindowFrame);
    ImGui::Checkbox("Mjeri gustinu (usporava)", &m_measureWindow);
    if (!m_measureWindow) return;
    ImGui::Text("Gustina  soba %.3f  ->  otvor %.3f  ->  vani %.3f", m_reading.inside, m_reading.opening, m_reading.outside);
    ImGui::Text("Najvise  soba %.3f      otvor %.3f      vani %.3f", m_readingPeak.inside, m_readingPeak.opening, m_readingPeak.outside);
}

// Read every tenth step without waiting for the GPU, so the numbers are a little late.
void BuildingScene::DrawDuctReading(const char* name, std::size_t number) const {
    const std::vector<smoke::gpu::DuctAir>& ducts = smoke::gpuSceneSettings().ducts;
    if (number >= ducts.size() || number >= m_ductFlows.size()) {
        ImGui::Text("%-18s  -", name);
        return;
    }
    const smoke::gpu::DuctAir& d = ducts[number];
    const float flow = m_ductFlows[number];
    if (d.fanLast < d.fanFirst) ImGui::Text("%-18s %5.2f m3/s   ventilator ne radi", name, double(std::fabs(flow)));
    else ImGui::Text("%-18s %5.2f m3/s   ventilator %3.0f Pa", name, double(std::fabs(flow)), double(smoke::gpu::fanPressureAt(d, flow)));
}

// D43. A closed grille is a solid cell like the rest of the duct.
void BuildingScene::DrawVentilation() {
    Ventilation& v = m_building.ventilation;
    if (ImGui::Button(m_ductDemo == DuctDemo::Off ? "Demo: vatra, zaklopke, odvod" : "Prekini demo"))
        m_ductDemo == DuctDemo::Off ? StartDuctDemo() : StopDuctDemo("Demo prekinut.");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Pocinje ispocetka: zatvori vrata i prozore prizemlja i pojaca vatru, pa pokaze kruzenje, zatvaranje zaklopki i odvod.");
    ImGui::SeparatorText("Kanali (kvacica = otvorena resetka)");
    bool changed = ImGui::Checkbox("Kanali pod plafonom prizemlja", &v.on);
    ImGui::BeginDisabled(!v.on);
    for (const bool exhaust : {false, true}) {
        if (ImGui::RadioButton(exhaust ? "Odvod napolje" : "Kruzenje", v.outside == exhaust)) {
            v.setExhaust(exhaust);
            changed = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(exhaust ? "Klapne prema vani otvorene, ostava zatvorena: dim izlazi iz zgrade, svjez zrak ulazi u kuhinju."
                                      : "Klapne prema vani zatvorene: zrak kruzi izmedju kuhinje i ostave i nosi dim tamo.");
        if (!exhaust) ImGui::SameLine();
    }
    for (std::size_t n = 0; n < buildingDucts().size(); ++n) {
        ImGui::PushID(static_cast<int>(n));
        ImGui::Text("%-10s", buildingDucts()[n].name);
        for (std::size_t g = 0; g < 3; ++g) {
            ImGui::SameLine();
            changed = ImGui::Checkbox(buildingDucts()[n].grilles[g].name, &v.open[n][g]) || changed;
        }
        ImGui::PopID();
    }
    ImGui::Checkbox("Ventilator u kanalu", &v.fan);  // read by Step
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Systemair MUB 042: najvise %.2f m3/s bez otpora, %.0f Pa bez protoka.\nU odvodu radi jos jedan isti u kanalu za svjez zrak, da dim ne izlazi i tuda.", double(kDuctFanFlow), double(kDuctFanPressure));
    ImGui::Text("Zaklopke u zidu kuhinje");
    constexpr std::pair<Damper, const char*> kDampers[] = {{Damper::Open, "Otvorene"}, {Damper::Closed, "Zatvorene"}, {Damper::Automatic, "Automatske"}};
    for (const auto& [damper, name] : kDampers) {
        if (damper != Damper::Open) ImGui::SameLine();
        if (ImGui::RadioButton(name, v.damper == damper)) {
            v.damper = damper;
            changed  = true;
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("U kruzenju se obje zatvore kad jedan osigurac dodje do %.0f C, a ventilator stane.\nU odvodu ostaju otvorene, da dim moze izaci.", double(kFuseCelsius));
    if (v.on && m_fuseCelsius.size() == 2)
        ImGui::Text("Kod zaklopki: odvod %.0f C, svjez zrak %.0f C%s", double(m_fuseCelsius[0]), double(m_fuseCelsius[1]), v.dampersClosed() ? "  (zatvorene)" : "");
    if (v.tripped && ImGui::Button("Otvori zaklopke ponovo")) {
        v.tripped = false;
        changed   = true;
    }
    ImGui::EndDisabled();
    if (v.on)
        for (std::size_t n = 0; n < buildingDucts().size(); ++n) DrawDuctReading(buildingDucts()[n].name, n);
    if (!changed) return;
    m_fixedDirty = true;
    RebuildDucts();
}

// A tick means open. The door slides there while the simulation runs.
void BuildingScene::DrawDoors() {
    ImGui::SeparatorText("Vrata (kvacica = otvorena)");
    const auto all = [&](float goal) {
        for (DoorState& door : m_doorStates) door.goal = goal;
    };
    if (ImGui::Button("Otvori sva")) all(1.0f);
    ImGui::SameLine();
    if (ImGui::Button("Zatvori sva")) all(0.0f);
    ImGui::SameLine();
    if (ImGui::Checkbox("Propustaju", &m_doorsLeak)) m_restDirty = true;
    if (m_doorsLeak) {
        ImGui::SetNextItemWidth(170.0f);
        ImGui::SliderFloat("Procjep oko zatvorenih (cm)", &m_doorGap, 0.2f, 5.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
    }
    if (!ImGui::BeginTable("doors", 2)) return;
    for (int storey = 0; storey < 2; ++storey) {
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", kStoreys[storey]);
        for (std::size_t n = 0; n < m_doorStates.size(); ++n) {
            if (buildingDoors()[n].storey != storey) continue;
            DoorState& door = m_doorStates[n];
            bool       open = door.goal > 0.5f;
            ImGui::PushID(static_cast<int>(n));
            if (ImGui::Checkbox(buildingDoors()[n].name, &open)) door.goal = open ? 1.0f : 0.0f;
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

// Where "Dodaj" puts a new object.
void BuildingScene::DrawNewPlace() {
    ImGui::Checkbox("Novo postavi ispred kamere", &m_newAtCamera);
    ImGui::SetNextItemWidth(120.0f);
    ImGui::Combo("Sprat za novo", &m_newStorey, kStoreys, 2);
    if (m_newAtCamera) ImGui::TextDisabled("Kad je kamera u zgradi, vazi njen sprat.");
    else ImGui::DragFloat2("Mjesto novog x, z (m)", &m_newPosition.x, 0.05f, -10.8f, 10.8f, "%.2f");
}

glm::vec3 BuildingScene::NewPlace() {
    if (m_newAtCamera) return InFrontOfCamera();
    return {m_newPosition.x, kStorey * static_cast<float>(m_newStorey), m_newPosition.y};
}

void BuildingScene::DrawFurnitureTab() {
    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::BeginCombo("Model", kModels[m_modelChoice].label)) {
        for (int n = 0; n < static_cast<int>(std::size(kModels)); ++n)
            if (ImGui::Selectable(kModels[n].label, n == m_modelChoice)) m_modelChoice = n;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Dodaj")) AddObjectOfKind(Kind::Furniture, asset(kModels[m_modelChoice].file), kModels[m_modelChoice].label, NewPlace());
    ImGui::InputText("Putanja .obj", m_objPath, sizeof(m_objPath));
    ImGui::SameLine();
    if (ImGui::Button("Ucitaj")) {
        const std::string path  = m_objPath;
        const std::size_t slash = path.find_last_of("/\\");
        AddObjectOfKind(Kind::Furniture, path, slash == std::string::npos ? path : path.substr(slash + 1), NewPlace());
    }
    DrawNewPlace();
    ImGui::SliderFloat("Brzina vuce (m/s)", &m_moveSpeedLimit, 0.5f, 6.0f, "%.1f");
    ImGui::SeparatorText("Postavljeno");
    if (ImGui::BeginChild("furniture-list", ImVec2(0.0f, 130.0f))) {
        for (int n = 0; n < static_cast<int>(m_objects.size()); ++n) {
            const Object& o = *m_objects[static_cast<std::size_t>(n)];
            if (o.Kind() != Kind::Furniture) continue;
            char label[128];
            std::snprintf(label, sizeof(label), "%s (%s)##%d", o.Name().c_str(), kStoreys[o.position.y > kStorey - 0.1f ? 1 : 0], n);
            if (ImGui::Selectable(label, m_selected == n)) m_selected = n;
        }
    }
    ImGui::EndChild();
    ImGui::SeparatorText("Porozni namjestaj");
    ImGui::SliderFloat("Otpor sigma (1/s)", &m_porousDrag, 0.0f, 100.0f, "%.1f");
    if (ImGui::IsItemDeactivatedAfterEdit()) m_restDirty = true;
    ImGui::SliderFloat("Filter dima fi (1/s)", &m_porousFilter, 0.0f, 50.0f, "%.1f");
    if (ImGui::IsItemDeactivatedAfterEdit()) m_restDirty = true;
}

// One time for the whole scene: sources, air and fans.
void BuildingScene::DrawSpeed() {
    ImGui::SliderFloat("Brzina vremena", &m_timeSpeed, 0.1f, 3.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    if (ImGui::SmallButton("Stvarna brzina (1x)")) m_timeSpeed = 1.0f;
    ImGui::TextDisabled("Isto za izvore, zrak i ventilatore; ne zavisi od FPS.");
}

void BuildingScene::DrawSourcesTab() {
    DrawSpeed();
    ImGui::Separator();
    const int count = CountKind(Kind::Source);
    ImGui::Text("Izvora: %d / %d", count, smoke::kMaxSources);
    ImGui::SameLine();
    ImGui::BeginDisabled(count >= smoke::kMaxSources);
    if (ImGui::Button("Dodaj izvor")) AddObjectOfKind(Kind::Source, asset("source_marker.obj"), "Izvor", NewPlace() + glm::vec3(0, 0.25f, 0));
    ImGui::EndDisabled();
    DrawNewPlace();
    ImGui::Checkbox("Oznaci odabrani izvor", &m_showSourceMarker);
    smoke::GpuSceneSettings& settings = smoke::gpuSceneSettings();
    ImGui::Checkbox("Svaki izvor svoja boja", &settings.colours.enabled);
    if (settings.colours.enabled) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Zadane boje")) settings.colours.rgb = smoke::gpu::SourceColours{}.rgb;
        ImGui::TextDisabled("Nova boja vazi za dim koji tek izlazi iz izvora.");
    } else {
        ImGui::TextDisabled("Jedna boja za sav dim: tab Prikaz.");
    }
    ImGui::Checkbox("Izvori kao kugle (kao na CPU-u)", &settings.sourcesAsSpheres);

    int number = 0, removeIndex = -1;
    for (int n = 0; n < static_cast<int>(m_objects.size()); ++n) {
        Object& o = *m_objects[static_cast<std::size_t>(n)];
        if (o.Kind() != Kind::Source) continue;
        ImGui::PushID(n);
        ImGui::Separator();
        char label[128];
        std::snprintf(label, sizeof(label), "%d. %s", number + 1, o.Name().c_str());
        if (ImGui::Selectable(label, m_selected == n, 0, ImVec2(150.0f, 0.0f))) m_selected = n;
        ImGui::SameLine();
        if (ImGui::Checkbox("ukljucen", &o.source.enabled)) {
            o.source.expired = false;
            if (o.source.enabled) o.source.elapsed = 0.0f;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Ukloni")) removeIndex = n;
        if (settings.colours.enabled) ImGui::ColorEdit3("Boja", settings.colours.rgb[static_cast<std::size_t>(number)].data());
        if (ImGui::DragFloat3("Pozicija (m)", &o.position.x, 0.02f, -10.8f, 10.8f, "%.2f")) {
            ClampToStorey(o);
            SyncRenderItem(o);
        }
        if (ImGui::SliderFloat("Radijus (m)", &o.source.radius, 0.05f, 1.0f, "%.2f")) SyncRenderItem(o);
        ImGui::SliderFloat("Meki rub", &o.source.softEdge, 0.0f, 1.0f, "%.2f");
        ImGui::SliderFloat("Gustina/s", &o.source.densityRate, 0.0f, 50.0f, "%.1f");
        ImGui::SliderFloat("Temperatura/s", &o.source.temperatureRate, 0.0f, 50.0f, "%.1f");
        if (ImGui::Checkbox("Tajmer", &o.source.timed)) o.source.Restart();
        if (o.source.timed) {
            ImGui::SliderFloat("Trajanje (s sim.)", &o.source.duration, 0.5f, 120.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            if (o.source.expired) ImGui::TextUnformatted("isteklo");
            else ImGui::Text("jos %.1f s", o.source.Remaining());
            ImGui::ProgressBar(o.source.Remaining() / o.source.duration, ImVec2(130.0f, 0.0f), "");
            ImGui::SameLine();
            if (ImGui::SmallButton("Pokreni ponovo")) {
                o.source.Restart();
                o.source.enabled = true;
            }
        }
        ImGui::PopID();
        ++number;
    }
    if (removeIndex >= 0) RemoveObject(removeIndex);
}

void BuildingScene::DrawFansTab() {
    const int count = CountKind(Kind::Fan);
    ImGui::Text("Ventilatora: %d / %d", count, smoke::kMaxFans);
    ImGui::SameLine();
    ImGui::BeginDisabled(count >= smoke::kMaxFans);
    if (ImGui::Button("Dodaj ventilator")) {
        // It blows away from the camera, the way the user is looking.
        const glm::vec3 eye = GetCamera().GetPosition();
        if (Object* fan = AddObjectOfKind(Kind::Fan, asset("fan.obj"), "Ventilator", NewPlace()); fan && m_newAtCamera) {
            fan->yawDegrees = glm::degrees(std::atan2(-(fan->position.z - eye.z), fan->position.x - eye.x));
            ClampToStorey(*fan);
            SyncRenderItem(*fan);
        }
    }
    ImGui::EndDisabled();
    DrawNewPlace();
    ImGui::Checkbox("Prikazi domet svih", &m_showFanReach);
    // Up to 3: more moves hardly more smoke (GPU-009).
    ImGui::SliderFloat("Jaci rub (svi)", &m_rimBoost, 0.0f, 3.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Koliko jako duvaju ivice mlaza. Vise pomjera vise dima, ali on vise i kruzi po sobi.");
    ImGui::TextWrapped("Plavi konus je mlaz (odabrani ga uvijek pokazuje). Dim je pod plafonom, pa ventilator koji duva vodoravno "
                       "pomjera zrak ispod njega: nagni ga gore da zahvati dim.");
    int number = 0, removeIndex = -1;
    for (int n = 0; n < static_cast<int>(m_objects.size()); ++n) {
        Object& o = *m_objects[static_cast<std::size_t>(n)];
        if (o.Kind() != Kind::Fan) continue;
        ImGui::PushID(n);
        ImGui::Separator();
        char label[48];
        std::snprintf(label, sizeof(label), "Ventilator %d", ++number);
        if (ImGui::Selectable(label, m_selected == n, 0, ImVec2(100.0f, 0.0f))) m_selected = n;
        ImGui::SameLine();
        ImGui::Checkbox("ukljucen", &o.fan.enabled);
        ImGui::SameLine();
        if (ImGui::SmallButton("Ukloni")) removeIndex = n;
        bool moved = ImGui::DragFloat3("Pozicija (m)", &o.position.x, 0.02f, -10.8f, 10.8f, "%.2f");
        bool done  = ImGui::IsItemDeactivatedAfterEdit();
        moved |= ImGui::SliderFloat("Smjer lijevo-desno", &o.yawDegrees, -180.0f, 180.0f, "%.0f deg");
        done |= ImGui::IsItemDeactivatedAfterEdit();
        moved |= ImGui::SliderFloat("Nagib gore-dolje", &o.pitchDegrees, -60.0f, 60.0f, "%.0f deg");
        done |= ImGui::IsItemDeactivatedAfterEdit();
        if (moved) {
            ClampToStorey(o);
            SyncRenderItem(o);
        }
        if (ImGui::Button("Usmjeri prema vratima")) AimFanAtDoor(o);
        ImGui::SameLine();
        if (ImGui::Button("Usmjeri prema prozoru")) AimFanAtWindow(o);
        if (ImGui::Button("Nagni u dim")) {
            o.pitchDegrees = kFanTilt;
            ClampToStorey(o);
            SyncRenderItem(o);
            if (o.fan.solid) m_restDirty = true;
        }
        ImGui::SliderFloat("Radijus (m)", &o.fan.radius, 0.05f, 1.5f, "%.2f");
        ImGui::SliderFloat("Sirenje mlaza", &o.fan.spread, 0.0f, 0.6f, "%.2f");
        ImGui::SliderFloat("Domet (m)", &o.fan.reach, 0.2f, 12.0f, "%.1f");
        ImGui::SliderFloat("Brzina zraka (m/s)", &o.fan.speed, 0.0f, 8.0f, "%.1f");
        ImGui::SliderFloat("Odziv (1/s)", &o.fan.response, 0.5f, 20.0f, "%.1f");
        if (ImGui::Checkbox("Kuciste je prepreka", &o.fan.solid) || (done && o.fan.solid)) m_restDirty = true;
        ImGui::PopID();
    }
    if (removeIndex >= 0) RemoveObject(removeIndex);
}

void BuildingScene::DrawSelected() {
    if (m_selected < 0 || m_selected >= static_cast<int>(m_objects.size())) return;
    Object& o = *m_objects[static_cast<std::size_t>(m_selected)];
    ImGui::SeparatorText("Odabrano");
    ImGui::Text("%s  (%zu trouglova)", o.Name().c_str(), o.TriangleCount());
    // The picture follows every change, the obstacles only the finished one.
    bool moved = ImGui::DragFloat3("Pozicija (m)##selected", &o.position.x, 0.02f, -10.8f, 10.8f, "%.2f");
    bool done  = ImGui::IsItemDeactivatedAfterEdit();
    int  storey = o.position.y > kStorey - 0.1f ? 1 : 0;
    const float above = o.position.y - kStorey * static_cast<float>(storey);
    if (ImGui::Combo("Sprat##selected", &storey, kStoreys, 2)) {
        o.position.y = above + kStorey * static_cast<float>(storey);
        moved = done = true;
    }
    if (o.Kind() != Kind::Source) {
        moved |= ImGui::SliderFloat("Rotacija (deg)##selected", &o.yawDegrees, -180.0f, 180.0f, "%.0f");
        done |= ImGui::IsItemDeactivatedAfterEdit();
    }
    if (o.Kind() == Kind::Furniture) {
        moved |= ImGui::SliderFloat("Skala##selected", &o.scale, 0.25f, 3.0f, "%.2f");
        done |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::Combo("Tip prepreke##selected", &o.mode, kModes, 3)) moved = done = true;
    }
    if (moved) {
        ClampToStorey(o);
        SyncRenderItem(o);
        if (m_moving == m_selected) m_moveTarget = o.position;
    }
    if (done && (o.Kind() == Kind::Furniture || (o.Kind() == Kind::Fan && o.fan.solid))) m_restDirty = true;
    if (ImGui::Button("Ukloni odabrano")) RemoveObject(m_selected);
}
