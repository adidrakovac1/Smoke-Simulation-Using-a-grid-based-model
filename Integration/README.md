# Integration: dim u rendereru (M-VIZ)

Ovaj folder je **jedino mjesto koje poznaje i `Solver/` i `Renderer/`** (ARCHITECTURE.md, odjeljci 1, 6 i 8).
Solver i dalje nema OpenGL, a Renderer i dalje ne zna da dim postoji.

![Dim na 64³](../docs/plan/img/mviz_64.png)

## Kako se gradi i pokreće

Gradi se zajedno s Rendererovom test aplikacijom (nije samostalan projekat). Instalacija alata po sistemu
(Windows, macOS, Linux) je u [glavnom README-u](../README.md#šta-se-gradi). Windows:

```
cmake -S Renderer -B Renderer/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build Renderer/build --parallel
cd Renderer
build\test-app\TestApp.exe
```

- Program se pokreće **iz foldera `Renderer/`**, jer Renderer svoje shadere i `config/settings.json` traži
  relativno od radnog foldera.
- `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` kaže CMake-u da koristi već preuzete biblioteke. Bez toga Rendererov
  CMake pri svakom konfigurisanju pokušava osvježiti `stb` (prati granu `master`) i na PC-2 pada na git
  konfliktu. Pri **prvoj** gradnji na novom računaru opcija se izostavlja, da se biblioteke preuzmu.
- `-DCMAKE_BUILD_TYPE=Release` se navodi izričito: Rendererov CMake sam ne bira tip gradnje, a solver je
  pisan i mjeren samo u Release gradnji.
- Terrain scena se otvara prva i prikazuje dim kao komponentu. Kontrole su dostupne iz stavke Smoke u glavnom meniju.
- Redoslijed scena (tipke `1`, `2`, ...): Terrain, Bistro (samo ako su njeni modeli preuzeti), četiri Capture
  scene, scena dima, scena kuće.
- Svaka scena u aplikaciji dobija globalni sistem dima; u meniju Smoke moguće je dodati više nezavisnih volumena i zadati im XYZ poziciju i dimenzije.
- Svaka kutija ima svoj solver s istim postavkama kao scena dima (`CpuParallel`, red-black SOR;
  `smokeviz::VisualizationSolverConfig()`, odluke D19 do D21). Kutije se računaju jedna za drugom, jedan korak po frejmu.
  Od D26 su niti OpenMP: sve kutije dijele iste niti OpenMP runtimea, a kako niti čekaju bira `OMP_WAIT_POLICY` pri
  pokretanju programa (bez nje libgomp kratko vrti, pa spava).

### macOS

```
cmake -S Renderer -B Renderer/build -DCMAKE_BUILD_TYPE=Release
cmake --build Renderer/build --parallel
cd Renderer
./build/test-app/TestApp        # ili ./run.sh
```

- `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` se, kao i na Windowsu, dodaje tek poslije prve gradnje.
- Na macOS-u `TestApp` sam prelazi u folder `Renderer/` ako u radnom folderu nema `assets/shaders`, pa se može
  pokrenuti i iz drugog foldera ili dvoklikom iz Findera (`main.cpp`, samo iza `#ifdef __APPLE__`).
- macOS ima najviše OpenGL 4.1. Renderer zato na macOS-u ima zamjene za funkcije iz 4.2/4.3 i raspored UI-a za
  Retina ekran, sve iza `#ifdef __APPLE__` (ARCHITECTURE.md, odjeljak 6, tačka 7). Na Windowsu se ništa ne mijenja.
- Razlike u odnosu na Windows: meni "Cascade Preview" ne prikazuje slike kaskada sjena; AppleClang nema
  OpenMP, pa bez `libomp` `CpuParallel` radi na jednoj niti i dim je sporiji. `brew install libomp` nije dovoljan:
  CMake-u se putanje daju ručno (`-DOpenMP_CXX_FLAGS=...`, glavni [README](../README.md#macos)); AVX2 jezgra
  se na Apple Silicon ne grade. Bistro scena se ne učita ako njeni `.fbx` modeli nisu preuzeti, kao i na Windowsu.

Upravljanje: desna tipka miša i pomjeranje rotira kameru oko kutije, točkić približava, WASD pomjera centar,
F12 snima sliku (`smoke_screenshot_N.png` u radnom folderu).

## Dijelovi

| Fajl | Šta je | Odakle dolazi | Ko ga koristi |
| :--- | :--- | :--- | :--- |
| `SmokeScene` | Scena: drži jedan `SmokeSolver`, pod, svjetlo i kameru | Rendererova klasa `Scene` (tri "kuke": `OnUpdate`, `OnPostRender`, `OnImGuiRender`); ARCHITECTURE.md, odjeljak 8 | `Renderer/test-app/src/main.cpp` je registruje |
| `SmokeVolume` | Ponovo upotrebljiva komponenta: solver, 3D tekstura, ray-marching dima i `.obj` prepreke u pomjerljivoj kutiji | Host scena joj prosljeđuje svoju kameru i svjetlo | `TerrainScene`, `SmokeScene` i globalni `SmokeSystem` |
| `Texture3D` | 3D tekstura s jednim float kanalom; u njoj je gustina dima na grafičkoj kartici | Renderer ima samo 2D teksture, pa je pišemo sami | `SmokeScene` je puni svaki frejm, shader iz nje čita |
| `VolumeRaymarchPass` | Crta dim: zraka kroz kutiju, uzorkovanje, prozirnost | [Crane07] (GPU Gems 3, pogl. 30), Beer-Lambertov zakon | `SmokeScene::OnPostRender` |
| `BoxOutline` | 12 ivica kutije kao linije | pomoć pri razvoju: kutija je inače nevidljiva | `SmokeScene::OnPostRender` |
| `HouseScene` (+ `HouseSceneUI.cpp`) | Scena kuće: jedna kutija solvera = unutrašnjost kuće; namještaj, 1 do 8 izvora, 0 do 8 ventilatora; panel kroz meni Smoke | D22 (PLAN.md, OBSTACLES.md odjeljak 9, MATH.md odjeljak 3) | `Renderer/test-app/src/main.cpp` je registruje (zadnja scena) |
| `SceneObject` | Jedan postavljeni `.obj` u metrima: isti `Transform` za crtanje i za voxelizer | D22; obrazac `ObstacleObject` (OBSTACLES.md 2.2) | `HouseScene` |
| `MousePicker.h` | Zraka kroz piksel, presjek s kvadrom i s ravni poda | D22 | `HouseScene::HandleMouse` (lijevi klik bira i vuče) |
| `MeshBuild` | Rendererova mreža s ravnim normalama iz trouglova | izdvojeno iz `ObstacleObject` | `ObstacleObject`, `SceneObject` |
| `SmokeSystem` | Skup kutija dima jedne scene i prozor "Dimovi" (dodaj, ukloni, uredi) | D21 (ARCHITECTURE.md, odjeljak 6, tačka 5) | `SmokeScene` (dodatne kutije), `TerrainScene`, ostale scene preko `main.cpp` |
| `SolverSetup.h` | `VisualizationSolverConfig()`: D19/D20 postavke solvera za svaku kutiju | D19, D20 (PERF_LOG.md, P-005), D21 | `SmokeScene`, `SmokeVolume` |
| `SmokeUI` | ImGui panel: mreža, parametri, izvor, položaj kutije, prepreka, prikaz, vremena | parametri su `smoke::SmokeParams`, vremena `smoke::StepTimings` | `SmokeScene::OnGlobalSmokeUI`, `SmokeVolume::DrawUI` |
| `Screenshot` | Snima prozor u PNG | `stb_image_write` (dio paketa `stb` koji Renderer već preuzima) | F12, dugme u panelu, automatska provjera |
| `shaders/` | GLSL izvor za dim i okvir | | učitava ih Rendererov `ShaderProgram` |

## Šta se dešava u jednom frejmu

1. **`OnUpdate`**: jedan korak simulacije, `solver.step()`, s korakom `dt` iz parametara (ne s vremenom frejma).
   Jedan korak po frejmu u glavnoj niti je odluka D17; fiksan `dt` čuva determinizam (isti ulaz daje isti izlaz).
2. Renderer crta neprozirne objekte (pod) u HDR bafer.
3. **`OnPostRender`** (poslije neprozirnih objekata, prije tone mappinga):
   - `Texture3D::Upload` kopira gustinu u teksturu,
   - `BoxOutline` crta ivice,
   - `VolumeRaymarchPass` crta dim preko svega.
4. Renderer radi bloom i tone mapping, pa **`OnImGuiRender`** crta panel i izvršava ono što je korisnik tražio
   (Apply, Reset, Jedan korak).

## Prenos gustine: bez kopiranja

Solver čuva polje s ghost slojem i paddingom reda, pa unutrašnje ćelije nisu jedna do druge u memoriji.
`smoke::DensityView` to opisuje: pokazivač na prvu unutrašnju ćeliju, `strideJ` (koliko floatova do sljedećeg
reda) i `strideK` (do sljedeće ravni).

OpenGL zna čitati baš takvu memoriju ako mu se kaže stvarna dužina reda i stvarni broj redova po ravni:
`GL_UNPACK_ROW_LENGTH = strideJ` i `GL_UNPACK_IMAGE_HEIGHT = strideK / strideJ`. Zato `glTexSubImage3D` čita
direktno iz solverovog niza, **bez međukopije**. Poslije poziva te dvije postavke vraćamo na 0, jer su globalne
i Rendererova učitavanja tekstura računaju na zadane vrijednosti. Ako raspored jednom ne bude imao cijeli broj
redova po ravni, `Texture3D` sam prelazi na kopiranje u zbijen bafer.

Format teksture je `GL_R32F`: isti tip kao u solveru, pa drajver ništa ne pretvara. Na 128³ to je 8 MiB.
Izmjereno vrijeme prenosa ispisuje panel ("Prenos gustine na GPU").

## Kako se crta dim (ray marching)

Za svaki piksel:

1. **Zraka.** Kreće iz kamere kroz taj piksel. Smjer se dobije iz inverzne matrice pogleda i projekcije.
2. **Presjek s kutijom.** Metoda "ploča" (slab): zraka je u kutiji tamo gdje je istovremeno između dvije
   ravni po svakoj osi. Dobijemo ulaz `t0` i izlaz `t1`; ako zraka promaši kutiju, piksel se preskače.
3. **Koraci.** Dio zrake u kutiji dijelimo na N jednakih koraka dužine `ds`. U svakom čitamo gustinu `ρ` iz
   3D teksture (linearno filtriranje daje trilinearnu interpolaciju, istu ideju kao u advekciji solvera).
4. **Beer-Lambert.** Sloj debljine `ds` propušta `exp(−σ·ρ·ds)` svjetla, pa mu je neprozirnost
   `a = 1 − exp(−σ·ρ·ds)`. Vodimo `T`, koliko svjetla još prolazi do kamere:
   `boja += T·a·(boja dima · svjetlo)`, pa `T *= 1 − a`. Kad `T` padne ispod 0.01, prekidamo.
5. **Sjena u dimu.** Iz svakog uzorka pravimo nekoliko koraka prema svjetlu i sabiramo gustinu na tom putu;
   više dima između uzorka i svjetla znači tamniji uzorak. Zato dim ima svijetlu i tamnu stranu.
6. **Miješanje.** Shader vraća boju već pomnoženu neprozirnošću i `1 − T`; OpenGL računa
   `rezultat = dim + pozadina·(1 − neprozirnost)`.

`σ` je klizač "Gustina prikaza". To je postavka prikaza, ne fizike: ne mijenja simulaciju. Isto vrijedi za
broj koraka, sjenu, boju i jitter (jitter pomjera prvi uzorak po pikselu, da se umjesto "prstenova" vidi sitan šum).

## Ograničenja ove verzije

- **Zaklanjanje** radi od M-OBS: dubina scene je u teksturi (odluka D13), a shader dima prekida zraku na njoj.
  Prepreke iz `.obj` fajlova su opisane u `docs/plan/OBSTACLES.md`, odjeljak 7.
- **Kutija je poravnata s osama**, bez rotacije. "Gore" je +Y i u Rendereru i u solveru (uzgon).
- **128³ nije interaktivan** (oko 11 FPS na PC-2, RTX 4060 Ti; ograničava korak simulacije, ne crtanje). Za demo 64³.
- **Shaderi se čitaju iz izvornog foldera** (`Integration/shaders`, apsolutna putanja upisana pri gradnji), pa
  izmjena shadera ne traži ponovnu gradnju, ali se program ne može prenijeti bez tog foldera.
- **Shaderi nemaju liniju `#version`.** Dodaje je Rendererov `ShaderProgram` (GLSL 3.30 do 4.10, prema kontekstu).

## Provjera bez ruku

```
cd Renderer
set SMOKE_AUTOSHOT_STEPS=260
set SMOKE_AUTOSHOT_FILE=C:\putanja\slika.png
set SMOKE_AUTOSHOT_GRID=128        (opcionalno; zadano 64)
build\test-app\TestApp.exe
```

macOS / Linux (iz `Renderer/`): `SMOKE_AUTOSHOT_STEPS=260 SMOKE_AUTOSHOT_FILE=slika.png ./build/test-app/TestApp`.

Program uradi zadani broj koraka, snimi sliku prozora i zatvori se. Tako su napravljene slike u `docs/plan/img/`.

## Scena kuće (D22)

Zadnja scena u listi ("Smoke: house"). Panel se otvara dugmetom **Smoke** u gornjoj traci.

- **Kamera:** FreeFly; desni klik i miš gledaju, WASD hoda, Space/Ctrl gore i dolje. Dugmad "Pogled iz sobe" i
  "Pogled odozgo" (odozgo se plafon sakrije).
- **Namještaj:** kartica Namjestaj, izbor modela pa "Dodaj", ili putanja do bilo kojeg `.obj` (u metrima) pa
  "Ucitaj". Lijevi klik na objekat ga bira i vuče po podu; R okreće za 90 stepeni, Delete uklanja. Tačna pozicija,
  rotacija, skala i tip prepreke (puni, ljuska, porozni) su u dijelu "Odabrano".
- **Izvori:** kartica Izvori, 1 do 8; svaki ima poziciju, radijus i jačinu, i može se isključiti. Prvi se ne uklanja.
  "Tajmer" gasi izvor poslije zadanog broja sekundi simulacije (dim ostaje). Odabrani izvor ima tanku oznaku od tri
  kružnice, koja se može sakriti.
- **Prozor** (D25): izabrani prozor je uokviren, a gustina u sobi, otvoru i vani se mjeri u običnoj simulaciji
  (OBSTACLES.md, 12). Ventilator se okreće dugmetom "Usmjeri prema prozoru".
- **Ventilatori:** kartica Ventilatori, 0 do 8; pozicija, smjer (lijevo-desno, nagib), radijus i domet cilindra,
  brzina zraka (m/s) i odziv, "Kućište je prepreka". Prozirni plavi cilindar pokazuje gdje ventilator gura zrak.
- **Rezolucija:** ćelija 0.10, 0.075 (zadano) ili 0.06 m, dugme "Primijeni".
- Kuća ima prozore koji se otvaraju i zatvaraju ("Prozori otvoreni"; kroz otvorene dim izlazi),
  drveni pod, travu oko kuće i plavo nebo.
- Modeli se prave skriptom: `python tools/make_house_meshes.py` (izlaz u `Integration/assets/house/`).
- Provjera bez ruku: `SMOKE_SCENE_SHOT_INDEX=6 SMOKE_SCENE_SHOT_FRAMES=600 SMOKE_SCENE_SHOT_FILE=kuca.png`, uz
  `SMOKE_HOUSE_VIEW=above` (pogled odozgo), `SMOKE_HOUSE_FAN=1` (probni ventilator), `SMOKE_HOUSE_CELL=0|1|2`,
  `SMOKE_HOUSE_WINDOW=1` (ventilator prema prozoru, kamera vani), `SMOKE_HOUSE_TIMER=X`, `SMOKE_HOUSE_SELECT=1` (oznaka izvora).
  Indeks 6 važi kad se Bistro scena ne učita (modela nema u repozitoriju); inače 7.
