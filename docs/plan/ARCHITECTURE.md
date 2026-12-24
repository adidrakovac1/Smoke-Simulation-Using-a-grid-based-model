# ARCHITECTURE: arhitektura projekta simulacije dima

Ovaj dokument opisuje kako je projekat podijeljen na cjeline, šta svaka cjelina smije
a šta ne smije, i kako se spajaju. Čita se prije pisanja ijedne linije koda.

Povezani dokumenti: [PLAN.md](PLAN.md) (šta i kojim redom), [MATH.md](MATH.md) (matematika
simulacije), [VERIFICATION.md](VERIFICATION.md) (kako provjeravamo tačnost i mjerimo).

---

## 1. Osnovna ideja: tri sloja, jedan smjer ovisnosti

```
 ┌──────────────────────────────────────────────────────────────┐
 │  Integration/   (zadnji milestone, M-VIZ)                    │
 │  SmokeScene, Texture3D, VolumeRaymarchPass, ImGui panel      │
 │  Jedino mjesto koje poznaje i Solver i Renderer.             │
 └───────────────┬──────────────────────────┬───────────────────┘
                 │ uključuje                │ uključuje
                 ▼                          ▼
 ┌───────────────────────────┐   ┌──────────────────────────────┐
 │  Solver/   (NAŠ KOD)      │   │  Renderer/   (TUĐI KOD)      │
 │  Čisti C++20, bez OpenGL, │   │  OpenGL 4.6, GLFW, ImGui...  │
 │  bez GLM, bez Renderera.  │   │  Ne zna da Solver postoji.   │
 └───────────────────────────┘   └──────────────────────────────┘
```

**Pravila (ne krše se bez dogovora cijelog tima):**

1. `Solver/` ne uključuje nijedan header iz `Renderer/`, OpenGL-a, GLFW-a ni GLM-a. Zavisi samo
   od standardne biblioteke. Zato se može graditi, testirati i mjeriti na bilo kojem računaru,
   čak i bez grafičke kartice.
2. `Renderer/` ne uključuje ništa iz `Solver/`. Renderer ne zna da dim postoji.
3. Samo `Integration/` uključuje oba. To je jedino mjesto gdje se spajaju.
4. Izmjene u `Renderer/` su dozvoljene samo na mjestima navedenim u odjeljku 6.

**Zašto ovako?**
- Renderer je tuđ kod (prethodni tim), velik (oko 16 000 linija) i ima svoja pravila. Ako ga
  ne diramo, nema konflikata pri spajanju i nema rizika da nešto pokvarimo.
- Mjerenja ubrzanja moraju biti čista. Ako solver radi u konzolnom programu bez prozora,
  vrijeme nije zagađeno crtanjem.
- OpenMP i SIMD mijenjaju samo `Solver/`; GPU implementacija ide u zaseban folder `GPU/` (D27). Renderer ostaje isti.
- Svako od troje može raditi na svom dijelu bez čekanja drugih.

---

## 2. Struktura foldera

```
Smoke-Simulation-Using-a-grid-based-model/
├── CLAUDE.md                  pravila za Claude CLI (čita ga automatski)
├── README.md
├── docs/
│   ├── CPU_literatura/        radovi za CPU dio (PDF)
│   ├── GPU_literatura/        radovi za GPU dio (PDF i README.md s pregledom)
│   ├── Windows_Setup_Uputstvo.pdf
│   ├── plan/                  ovi dokumenti (uključujući OPTIMIZATION.md i PERF_LOG.md)
│   └── reference/
│       └── PRS_Vektorizacija/ laboratorijski primjer vektorizacije (tuđi/stari kod, samo uzor)
│
├── perf/
│   └── results.csv            strojno čitljiva evidencija mjerenja (PERF_LOG.md)
│
├── Renderer/                  TUĐI KOD, ne diramo (osim odjeljka 6)
│
├── Solver/                    NAŠ KOD: simulacija dima (skelet postoji, vidi Solver/README.md)
│   ├── CMakeLists.txt         samostalan projekat, ne zavisi od Renderera
│   ├── README.md              kako se gradi i pokreće
│   ├── include/smoke/         javni headeri (ono što vide drugi)
│   │   ├── GridSize.h
│   │   ├── Field3D.h
│   │   ├── SmokeParams.h
│   │   ├── SolverConfig.h
│   │   ├── SmokeSolver.h      jedina klasa koju Integration poziva
│   │   ├── DensityView.h
│   │   ├── Diagnostics.h
│   │   └── StepTimings.h
│   ├── src/
│   │   ├── SmokeSolver.cpp
│   │   ├── SmokeState.h       interno (sva polja), nije javno
│   │   ├── Profiler.h         ScopedTimer
│   │   ├── Field3D.cpp
│   │   └── stages/            jedna datoteka po fazi koraka
│   │       ├── Stages.h            deklaracije faza, SlabRange
│   │       ├── Sources.cpp
│   │       ├── Forces.cpp          uzgon i vorticity confinement
│   │       ├── Advection.cpp       semi-Lagrangian
│   │       ├── Projection.cpp      divergencija, Jacobi, korekcija brzine
│   │       └── Boundary.cpp        rubni uslovi (set_bnd)
│   ├── apps/smoke_cli/main.cpp    konzolni program (bez prozora)
│   ├── tests/                     provjere tačnosti (doctest, odluka D5)
│   ├── third_party/doctest/       doctest.h, zapakovan u repozitorij (odluka D5)
│   ├── bench/                     smoke_bench: CSV po fazama, kalibracija, reference
│   └── reference/                 spremljeni referentni rezultati za poređenje verzija
│
└── Integration/               M-VIZ: spoj Solvera i Renderera (urađeno 2026-11-11, vidi Integration/README.md)
    ├── CMakeLists.txt         gradi se iz Renderer/test-app, nije samostalan
    ├── README.md              objašnjenje dijelova, prenosa gustine i ray marchinga
    ├── include/smokeviz/ i src/
    │   ├── SmokeScene.*           Scene koja drži SmokeSolver
    │   ├── Texture3D.*            GL 3D tekstura (Renderer je nema)
    │   ├── VolumeRaymarchPass.*   crtanje dima
    │   ├── BoxOutline.*           ivice kutije kao linije
    │   ├── ObstacleObject.*       .obj predmet: isti trouglovi za crtanje i za voxelizaciju (M-OBS)
    │   ├── SmokeUI.*              ImGui kontrole
    │   └── Screenshot.*           snimanje prozora u PNG
    ├── assets/                test meshevi: cube.obj, sphere.obj, blanket.obj (pravi ih tools/make_test_meshes.py)
    └── shaders/               volume_raymarch, box_outline, obstacle_mesh (.vert i .frag)
```

---

## 3. Podaci: kako čuvamo mrežu

### 3.1 Veličina mreže se mijenja u toku rada

Veličina nije zalijepljena u kod. Postoji struktura:

```cpp
struct GridSize { int nx = 64, ny = 64, nz = 64; };   // unutrašnje ćelije
```

- **Zadano 64³** (262 144 ćelija). Za testiranje i razvoj.
- **128³** (2 097 152 ćelija) za ozbiljnija mjerenja. Moguće i 32³, 96³, ili nekubično (npr. 64×128×64).
- Mijenja se na tri načina:
  1. u konzolnom programu parametrom: `smoke_cli --grid 128` ili `--nx 64 --ny 128 --nz 64`,
  2. u kodu pozivom `solver.resize(GridSize)`,
  3. u rendereru, u ImGui panelu (padajući izbornik 32 / 64 / 96 / 128 i dugme **Apply**).
- `resize()` ponovo alocira sva polja i resetuje simulaciju. Zbog toga je u meniju dugme
  Apply, a ne klizač koji bi alocirao memoriju svakog frejma.

Memorija (procjena, 17 polja tipa `float` po ćeliji, uključujući četiri privremena polja za
vorticity confinement): 64³ je oko 17 MB, 128³ oko 136 MB.

### 3.2 Raspored u memoriji

```cpp
class Field3D {
    // (nx+2) * (ny+2) * (nz+2) floatova: unutrašnje ćelije + sloj "ghost" ćelija oko njih
    float& at(int i, int j, int k);   // idx = i + sx * (j + sy * k)
};
```

- **Ghost sloj (1 ćelija oko kocke).** Isto kao u Stamovom kodu (`set_bnd`): rubne ćelije čuvaju
  vrijednosti za granične uslove, pa petlje u unutrašnjosti ne trebaju posebne `if`-ove za
  rubove. Razlog izbora: literatura koju imamo koristi baš tu konvenciju, pa je kod lako
  poredati s člankom.
- **`i` je najbrži indeks** (susjedne ćelije po x leže jedna do druge u memoriji). Kasnije
  SIMD vektorizira baš unutrašnju petlju po `i`, pa ovo ne mijenjamo.
- **Svako polje je poseban niz** (`density`, `u`, `v`, `w`, `pressure`, ...), ne struktura po
  ćeliji. Ovo se zove "structure of arrays" i bolje se vektorizira i bolje troši keš.
- **Poravnanje.** Nizovi se alociraju poravnato na 64 bajta (`std::aligned_alloc` ili vlastiti
  alokator). Za serijsku verziju ne mijenja ništa, ali kasnije SIMD to traži, a jeftino je to
  odmah uraditi kako bi se izbjegla preinaka.
- **Korak reda ("pitch").** Samo poravnat početak niza nije dovoljno: ako je red dug `nx + 2 = 66`
  floatova, red 1 ne počinje na granici od 32 bajta. Zato se širina reda (`strideJ`) zaokružuje
  na višekratnik od 8 floatova (kasnije 16 za AVX-512), a višak su "prazne" ćelije. `DensityView`
  to izražava preko `strideJ/strideK`. Razlog: lab o vektorizaciji pokazuje razliku poravnatih i
  neporavnatih učitavanja (OPTIMIZATION.md, T11). Ako ovo ne uradimo odmah, kasnije mijenja indeksiranje svuda.

### 3.3 Polja

| Polje | Šta je | Napomena |
| :--- | :--- | :--- |
| `density` ρ | koliko dima ima | ovo šaljemo rendereru |
| `temperature` T | temperatura | uzgon po Fedkiwu (vidi MATH.md, odluka D1) |
| `u`, `v`, `w` | brzina po x, y, z | |
| `pressure` p | pritisak | |
| `divergence` | pomoćno polje | za projekciju |
| `vorticityX/Y/Z`, `vorticityMagnitude` | privremena vrtložnost | samo za vorticity confinement; ne izlaže se javno |
| `*_prev` ili scratch | druga kopija za dvostruko baferovanje | advekcija i Jacobi čitaju staro, pišu novo |

---

## 4. Javni interfejs Solvera

Sve što ostatak projekta vidi nalazi se iza `SmokeSolver`. Skica (tačni potpisi se dogovaraju u
fazi 0):

```cpp
namespace smoke {

struct SmokeParams {          // sve se može mijenjati u toku rada
    float dt = 1.0f / 60.0f;
    int   jacobiIterations = 40;     // 20 do 80 po planu
    float buoyancyAlpha = 0.05f;     // eksperimentalno podešeno na 64^3
    float buoyancyBeta  = 2.0f;      // eksperimentalno podešeno na 64^3
    float ambientTemp   = 0.f;
    float vorticityEps  = 5.0f;      // M3 vizuelno podešeno na 64^3; 0 = isključeno
    float viscosity     = 0.f;       // 0 = preskoči difuziju brzine (kod dima je mala)
    float diffusion     = 0.f;
    // izvor dima: pozicija, radijus, jačina, temperatura
};

struct SolverConfig {
    GridSize   grid;                 // zadano 64^3
    SmokeParams params;
    // Backend backend = Backend::Serial;   // kasnije: OpenMP, Simd, Gpu
};

class SmokeSolver {
public:
    explicit SmokeSolver(const SolverConfig& cfg);

    void step(float dt);                         // JEDAN korak simulacije
    void reset();                                // briše polja
    void resize(const GridSize& newSize);        // realokacija + reset
    SmokeParams& params();                       // izmjena parametara u toku rada

    DensityView  density() const;                // samo za čitanje, za renderer
    Diagnostics  diagnostics() const;            // max |div|, ukupna masa, max brzina
    const StepTimings& lastTimings() const;      // vrijeme po fazama zadnjeg koraka
};

} // namespace smoke
```

`DensityView` je tanak opis memorije koju renderer može čitati, bez kopiranja:
```cpp
struct DensityView {
    const float* origin;   // pokazivač na prvu UNUTRAŠNJU ćeliju
    int nx, ny, nz;        // unutrašnje dimenzije
    int strideJ, strideK;  // koliko floatova preskočiti za j+1 (red) i k+1 (ravan)
};
// vrijednost(i,j,k) = origin[i + strideJ*j + strideK*k]
```
Time `Integration` može poslati u GPU samo unutrašnji dio (OpenGL ima parametre
`GL_UNPACK_ROW_LENGTH` i `GL_UNPACK_IMAGE_HEIGHT` upravo za preskakanje redova), ili prvo
kopirati unutrašnjost u kompaktan bafer.

**Odluka (M-VIZ, 2026-11-11): direktan prenos, bez međukopije.** `Texture3D::Upload` postavlja
`GL_UNPACK_ROW_LENGTH = strideJ` i `GL_UNPACK_IMAGE_HEIGHT = strideK / strideJ`, zove `glTexSubImage3D` nad
solverovim nizom i vraća postavke na 0. Kopiranje u zbijen bafer ostaje kao rezervni put ako raspored nema
cijeli broj redova po ravni. Format teksture je `GL_R32F`. Objašnjenje: `Integration/README.md`.

### Redoslijed unutar `step(dt)`

Slijedi plan iz našeg dokumenta ("Simulacije dima, grid model, naša zamisao"):

1. `addSources`: dodaj dim (i temperaturu) u nekoliko ćelija pri dnu.
2. Sile: `applyBuoyancy` (uzgon), opcionalno `applyVorticityConfinement`.
3. `advectVelocity`: brzina nosi samu sebe.
4. `project`: divergencija, Jacobi iteracije, korekcija brzine. **Najskuplji dio.**
5. `advectScalar` za gustoću (i temperaturu): popravljena struja nosi dim.

Svaka faza mjeri svoje vrijeme (`StepTimings`); dodatno se mjeri prosječno vrijeme jedne Jacobi
iteracije unutar projekcije, jer prije optimizacije moramo znati gdje se troši vrijeme.

---

## 5. Pravila kodiranja zbog kasnije paralelizacije

Serijska verzija se piše tako da kasnije OpenMP i SIMD ne traže prepisivanje. To ne znači da
sad paraleliziramo, nego da ne ugrađujemo prepreke:

1. **Svaka faza je slobodna funkcija** u `namespace smoke::serial`, koja prima polja i
   `SlabRange{k0, k1}` (raspon slojeva po z). Serijska verzija zove s punim rasponom. OpenMP
   kasnije podijeli raspon među nitima, a nijedan algoritam se ne mijenja.
   **Pregled u M4c (2026-11-12): gdje se raspon smije dijeliti.** Dijeliti se smiju **jezgra**: `addSources`,
   `applyBuoyancy`, `advectScalar` / `advectFields`, `computeDivergence`, `jacobiIteration`,
   `subtractPressureGradient`. Test `test_slab_range.cpp` ih zove u komadima i traži bit po bit isti rezultat.
   **Ne smiju** se zvati po komadima složene funkcije faza: `applyVorticityConfinement` (dva prolaza i
   `setBoundary` između njih; drugi prolaz čita |ω| iz susjednih slojeva), `advectVelocity` i `advectScalars`
   (zamjena bafera), `project` (`p = 0`, zamjene bafera, `setBoundary` poslije svake iteracije). One se zovu
   jednom po koraku s cijelim rasponom, a buduća paralelna verzija dijeli raspon **unutar** njih, oko poziva
   jezgra. `setBoundary` i petlje po listama prepreka (`Obstacles.cpp`) uopšte ne primaju raspon: rade nad
   cijelim poljem i u paralelnoj verziji ostaju serijski dio ili traže vlastitu podjelu.
   **Izuzetak D18 (2026-11-15):** eksperimentalni `std::thread` backend dijeli samo navedena jezgra po `SlabRange`;
   `setBoundary`, izvori i obrada rijetkih listi prepreka ostaju serijski. Rubni uslovi uzgona pozivaju se tek nakon
   što svi radnici završe jezgro. Backend se bira izričito; `Serial` ostaje zadani.
   **D19 (2026-11-17), zamjenjuje opis D18:** `SmokeSolver::step` pokreće cijeli korak u jednom `parallelRun`
   (`runStep` u `SmokeSolver.cpp`); serijski backend je isti kod s timom od jedne niti. Faze dijele `k` po nitima
   (`ThreadPool::slabOf`), a `serial::Team::sync()` (spin barijera, `ThreadPool.h`) stoji tamo gdje drugo jezgro čita
   slojeve drugih niti. `setBoundarySlab` (Boundary.cpp) popunjava ghost ćelije samo za planove jednog sloja, pa ih
   svaka nit radi za sebe. Petlje po listama prepreka ostaju na niti 0 između dvije barijere, istim redoslijedom.
   Jacobi ide kroz `jacobiWavefront` (JacobiWavefront.cpp): vremensko blokiranje, podjela po redovima `j`.
   Spojena jezgra: `vorticityPassSlab` / `confinementPassSlab` (Forces.cpp, nova brzina u `u0`, `v0`, `w0`) i
   `correctVelocityAndAdvectScalars` (Advection.cpp: gradijent pritiska + advekcija skalara). Stare funkcije faza
   (`project`, `applyVorticityConfinement`, ...) ostaju nepromijenjene: koriste ih testovi, `smoke_lab`, `smoke_prof
   --version m4` i `smoke_bench --convergence`, a test poredi novi korak sa starim bit po bit.
   **D26 (2026-12-06), zamjenjuje niti iz D19:** umjesto `parallelRun` korak je jedna `#pragma omp parallel
   num_threads(T)` regija; `Team` se gradi iz `omp_get_thread_num()` / `omp_get_num_threads()`, `Team::sync()` je
   `#pragma omp barrier`, a petlje po listama prepreka idu u `#pragma omp single` (jedna nit, barijera na kraju).
   Podjela po slojevima (`slabOf` u `SmokeSolver.cpp`) i redoslijed su isti, pa je i rezultat isti. `ThreadPool.h` je
   obrisan; vezanje niti za jezgra (`pinCurrentThread`) radi se jednom, u prvom koraku, jer libgomp na Windowsu
   nema `OMP_PROC_BIND`.
2. **Dvostruko baferovanje.** Advekcija i Jacobi čitaju iz starog polja, a pišu u novo. Tako
   nema trke podataka (jedan od ciljeva projekta). Zamjena polja je zamjena pokazivača.
3. **Bez skrivenog stanja.** Nema `static` pomoćnih nizova unutar funkcija, nema globalnih
   promjenljivih. Sve što funkcija koristi dobija kroz argumente.
4. **Unutrašnja petlja je `for (i ...)` po najbržem indeksu**, bez virtualnih poziva, bez `if`
   za rubove (za to služi ghost sloj) i bez pozivanja funkcija koje se ne mogu inlinovati.
5. **Determinizam.** Bez slučajnih brojeva u koraku. Isti ulaz daje isti izlaz (bit po bit u
   serijskoj verziji). To omogućava poređenje s paralelnim verzijama.
6. **Referentna verzija ostaje.** `smoke::serial` se ne briše kad dodamo `smoke::omp` ili
   `smoke::simd`. Ostaje kao tačna referenca za poređenje i za računanje ubrzanja.
7. **Bez `-ffast-math` i bez `-march=native` u referentnoj gradnji.** Prvo zato što mijenja
   rezultate, drugo da bi svi u timu dobili iste brojeve na različitim procesorima. SIMD faza
   uvodi vlastite oznake, i to **po fajlu** (npr. `-mavx2` samo za fajl s AVX2 jezgrima), uz provjeru
   podrške procesora u toku rada i rezervnu putanju, kao u laboratorijskom primjeru
   (`docs/reference/PRS_Vektorizacija/`). Gradnja mora biti **Release** (zadano u našem CMake-u).
8. **Dvije osnove za poređenje.** Pored referentne serijske gradnje (kompajler po zadanom) držimo i
   **B0**: ista serijska jezgra bez vektorizacije (`-fno-tree-vectorize`), kao `*_scalar.cpp` u labu.
   Ubrzanja računamo prema obje (OPTIMIZATION.md, odjeljak 2.3). Cijela procedura optimizacije
   i evidencije je u OPTIMIZATION.md i PERF_LOG.md.

---

## 6. Jedino mjesto gdje diramo Renderer

Renderer već ima ono što nam treba za crtanje dima:
- `Scene::OnPostRender()` se poziva nakon crtanja neprozirnih objekata, a prije tone mappinga
  (vidi `Application.cpp`). To je tačno mjesto iz našeg plana za volumni prolaz.
- `Scene::OnImGuiRender()` omogućava vlastiti ImGui panel (izbor veličine mreže i parametara).
- Nove scene se registruju u `test-app/src/main.cpp`.

Čega Renderer **nema** (zato ide u `Integration/`, ne u `Renderer/src`):
- **3D teksturu** (pretraga za `TEXTURE_3D` nije ništa našla). `Texture3D` pišemo sami.
- **Čitljiv depth buffer.** `HdrFramebuffer` ima depth kao renderbuffer, koji se ne može
  uzorkovati u shaderu. Posljedica: dim ne može biti zaklonjen objektima scene. Za demo u
  praznoj sceni to ne smeta. Ako zatreba, dvije su opcije (promjena depth-a u teksturu ili
  kopiranje depth-a nakon crtanja), i obje diraju Renderer. Odluka D13 (2026-11-11): radi se u M-OBS, promjenom depth-a u teksturu.

**Dozvoljene izmjene u `Renderer/` (cijeli popis):**
1. `Renderer/test-app/CMakeLists.txt`: dodati `add_subdirectory(../../Solver ...)`,
   `add_subdirectory(../../Integration ...)` i povezati `SmokeIntegration` s `TestApp`.
   **Urađeno 2026-11-11.** Iz Solvera se tu gradi samo biblioteka (`SMOKE_BUILD_CLI/TESTS/BENCH/LAB/PROF = OFF`).
2. `Renderer/test-app/src/main.cpp`: napraviti `SmokeScene` i dodati je u listu scena.
   **Urađeno 2026-11-11.** Scena dima je dodana na kraj liste (postojeće scene zadržavaju svoje tipke) i otvara se prva.
   Od D21 (tačka 5) prva se otvara Terrain, a scena dima ostaje zadnja u listi.

**Šta smo naučili o Rendereru pri spajanju (M-VIZ), bez izmjene njegovog koda:**
- "Gore" je +Y, isto kao uzgon u solveru.
- `ShaderProgram` sam dodaje liniju `#version` (najviše 4.10), pa je naši shaderi nemaju.
- Shadere i `config/settings.json` traži relativno od radnog foldera, pa se program pokreće iz `Renderer/`.
  Naše shadere zato ne stavljamo u `Renderer/assets`, nego ih čitamo iz `Integration/shaders` (putanja upisana pri gradnji).
- Neprozirni objekti se crtaju s odbacivanjem zadnjih strana; prednja strana je ona čiji su vrhovi u smjeru
  suprotnom od kazaljke na satu.
- `Scene::OnPostRender` se zove s vezanim HDR baferom i viewportom veličine tog bafera.
- CMake pri svakom konfigurisanju osvježava `stb` s grane `master`; na PC-2 to pada na git konfliktu. Zaobilazi
  se opcijom `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` u build folderu (koristi već preuzete biblioteke).

3. (D13, M-OBS) `Renderer/src/opengl/core/HdrFramebuffer.cpp` i pripadni header: depth iz renderbuffera u teksturu koja se
   može uzorkovati, da volumni prolaz ograniči zraku na dubinu scene. Prije i poslije provjeriti barem dvije postojeće scene.
   **Urađeno 2026-11-11.** Format je ostao `GL_DEPTH24_STENCIL8`, promijenjen je samo nosač (tekstura umjesto
   renderbuffera) i dodan `GetDepthTexture()`. Volumni prolaz teksturu ne traži od Renderera, nego pita OpenGL koja
   je vezana na trenutni framebuffer, pa se Rendererov interfejs ne mijenja. Provjera: scene Terrain, Capture:
   Baseline i Capture: Material Sweep snimljene prije i poslije (1280×720); razlikuje se samo 16 piksela brojača
   FPS-a u gornjoj traci.
3a. (M-OBS) `Renderer/test-app/src/main.cpp`: režim za provjeru bez ruku. Uz `SMOKE_SCENE_SHOT_INDEX=n` i
   `SMOKE_SCENE_SHOT_FILE=slika.png` program prikaže scenu `n` 90 frejmova, snimi prozor i izađe. Služi za
   poređenje postojećih scena prije i poslije izmjene u Rendereru.
4. Dalje izmjene u `Renderer/` samo uz upis u ovaj popis (šta i zašto).
5. (D21, 2026-11-21, PR #12 Adi, dopunjeno na grani `bugfix/podesavanja-d19`) Globalni meni **Smoke** i više kutija
   dima po sceni. Izmijenjeni fajlovi i razlog:
   - `src/include/scene/Scene.h`: virtualna kuka `OnGlobalSmokeUI(bool)` i tri `std::function` povratna poziva
     (`SetSmokeCallbacks`), da scena koju ne pišemo mi (npr. Capture scene) dobije dim bez izmjene svoje klase.
     Tipovi su skriveni iza `std::function`, pa `RendererLib` i dalje ne zavisi od Solvera ni od `Integration/`.
   - `src/opengl/app/Application.cpp`: poziva te kuke (korak, crtanje poslije `OnPostRender`, ImGui).
   - `src/include/ui/RendererUI.h`, `src/opengl/ui/RendererUI.cpp`: dugme **Smoke** u gornjoj traci
     (`showSmokePanel`, zadano isključeno). Paneli dima se vide tek kad se uključi.
   - `test-app/src/TerrainScene.cpp/.h`: Terrain drži jedan `smokeviz::SmokeSystem` s jednom kutijom iznad sredine terena.
   - `test-app/src/main.cpp`: Terrain je prva scena; ostalim scenama (osim Terrain i scene dima) se dodaje
     `SmokeSystem` preko `SetSmokeCallbacks`. Režim `SMOKE_SCENE_SHOT_INDEX` (3a) se ne mijenja, indeks je i dalje redni broj scene od 0.
   - `build.bat`, `run.bat`: putanje i MSYS2 okruženje za Windows; `run.bat` traži i `build-short`.
   Provjera 2026-11-21 (PC-2): snimci scena Terrain i Smoke preko `SMOKE_SCENE_SHOT_INDEX`, u logu svaka kutija
   prijavljuje `CpuParallel`. Gruba provjera više kutija (jedna sesija, 15 ponavljanja, medijan; nije unos u PERF_LOG):
   s 2 do 3 kutije korak jedne kutije je oko 1.1x sporiji nego s jednom kad niti spavaju (`Block`), a 1.6 do 1.8x
   kad vrte (`Spin`); zato i dodatne kutije koriste `Block`.
6. (D22, 2026-11-21, grana `feature/house-scene`) `test-app/src/main.cpp`:
   - pravi `smokeviz::HouseScene` i dodaje je **na kraj** liste (postojeće scene zadržavaju tipke; kuća je tipka 7
     kad se Bistro ne učita) i izuzima je iz petlje `SmokeSystem` (kao scenu dima);
   - režim 3a dobija `SMOKE_SCENE_SHOT_FRAMES` (zadano 90), jer se dim u kući širi duže.
   Ostalo je sve u `Integration/` (`HouseScene`, `SceneObject`, `MousePicker`, `MeshBuild`, `shaders/overlay_mesh.vert`).
   Odabir mišem ne traži izmjenu Renderera, ali **naučili smo** (prva proba, 2026-11-21: miš nije pomjerao ništa):
   Renderer preko cijelog 3D pogleda drži prozirni ImGui prozor `##VP_Overlay` (`RendererUI.cpp`) za svoje oznake,
   pa je `io.WantCaptureMouse` uvijek tačno i `InputManager` tada sakrije lijevo dugme. Zato `HouseScene` čita lijevo
   dugme direktno iz GLFW-a, a "miš je nad panelom" znači da je ImGui prozor pod mišem neki drugi, ne taj overlay
   (`imgui_internal.h`, `HoveredWindow`), osim kad je pod mišem neka njegova oznaka.
   Gruba provjera brzine (PC-2, jedna sesija, 15 ponavljanja, medijan; nije unos u PERF_LOG): korak na ćeliji
   0.075 m je 2.7x, a na 0.06 m 5.6x korak na 0.10 m; 8 izvora i 8 ventilatora mijenjaju korak u granicama šuma
   (−2 % do +4 %). Zadana ćelija je 0.075 m (aplikacija oko 68 FPS); 0.06 m ne staje u frejm od 60 FPS.
7. (2026-12-08, grana `bugfix/macos-gl41`) **Pokretanje na macOS-u.** macOS daje najviše OpenGL 4.1, a Renderer je
   koristio funkcije iz 4.2 i 4.3, pa je aplikacija padala (segfault) na prvom prolazu sjena. Na Retina ekranu je
   osim toga UI izlazio iz prozora. Sve izmjene su **samo unutar `#ifdef __APPLE__`**; kod koji vidi kompajler na
   Windowsu je isti kao prije (provjereno: fajlovi bez `__APPLE__` blokova i bez komentara jednaki su `HEAD` verziji).
   - `src/opengl/core/shadows/CascadedShadowMap.cpp`: na macOS-u `glTexImage3D` umjesto `glTexStorage3D` (4.2) i bez
     pregleda slojeva preko `glTextureView` (4.3). Sjene rade, nema samo slike kaskada u meniju.
   - `src/opengl/core/Renderer.cpp`: na macOS-u `shadowMapPreviewAvailable = false`, da meni "Cascade Preview" ne
     traži teksture koje ne postoje.
   - `src/opengl/core/TextureCubemap.cpp`: na macOS-u `glTexImage2D` za svaku stranu i mip nivo umjesto
     `glTexStorage2D` (4.2), s istim veličinama.
   - `src/opengl/ui/RendererUI.cpp`: na Retina ekranu framebuffer je u pikselima (npr. 2x veličina prozora), a ImGui
     raspoređuje u tačkama prozora. Na macOS-u se raspored UI-a računa iz `ImGui::GetIO().DisplaySize`; Renderer i
     dalje dobija punu veličinu u pikselima, a oznaka rezolucije prikazuje piksele.
   **Naučili smo:** `glad` je generisan za 4.6, pa se program gradi i na macOS-u, ali pokazivači na funkcije iz
   4.2+ ostaju prazni i poziv pada tek u toku rada. Shaderi nisu problem (`ShaderProgram` stavlja `#version` najviše 4.10).
   Na macOS-u (Apple clang) nema OpenMP-a bez `libomp`, pa `CpuParallel` radi na jednoj niti; AVX2 jezgra se ne grade.
   Provjera 2026-12-08 (Apple M4): gradnja Release, Terrain se otvara i aplikacija radi bez pada.
7a. (2026-12-08) **Pokretanje iz Findera na macOS-u.** `test-app/src/main.cpp`: Renderer traži `assets/` i
   `config/settings.json` relativno od radnog foldera. Program pokrenut dvoklikom dobija home folder kao radni,
   pa nijedan shader nije nađen i sve se crta zamjenskim magenta shaderom (sve "roze"). Na macOS-u, ako `assets/shaders`
   nije u radnom folderu, `main` prije svega drugog prelazi u najbliži folder iznad programa koji ima `assets/shaders`
   (prvo onaj koji ima i `config/`, tj. `Renderer/`; inače kopiju `assets/` pored programa). Samo unutar
   `#ifdef __APPLE__`; `unifdef -U__APPLE__` daje fajl jednak `HEAD` verziji.
   Provjera 2026-12-08: `TestApp` pokrenut iz `~`: u logu nema magenta shadera ni poruke da `settings.json` nedostaje.

Sve ostalo ostaje netaknuto. Ako se pojavi potreba za većom izmjenom, prvo se dogovara u timu
i upisuje u ovaj odjeljak.

---

## 7. Odluke koje su donesene i koje tek treba potvrditi

| Odluka | Stanje | Obrazloženje |
| :--- | :--- | :--- |
| Solver je odvojena biblioteka bez OpenGL-a | **Donesena** | odjeljak 1 |
| Veličina mreže se mijenja u toku rada, zadano 64³ | **Donesena** | po zahtjevu tima |
| Ghost sloj i Stamova konvencija | **Donesena** (D2) | literatura koristi isto |
| Spajanje preko `Integration/` (+ 2 izmjene u test-app) | **Urađeno** (M-VIZ, 2026-11-11; plan odobren kroz EXECUTION_PLAN.md) | najmanje diranje Renderera |
| Solver se gradi i pokreće potpuno bez Renderera | **Donesena** | `cmake -S Solver ...`, bez OpenGL-a i bez preuzimanja biblioteka |
| Alat za testove: doctest, header zapakovan u `Solver/third_party/doctest/` | **Donesena** (D5) | jedan header, brz; bez `FetchContent`, pa gradnja ne treba internet |
| Optimizacija u ovoj fazi samo sekvencijalna; paralelizacija nije milestone | **Donesena** (D8) | PLAN.md, M4 |

Ostala pitanja (temperatura da/ne, jedinice, granični uslovi na vrhu kutije) vode se kao
D1 do D8 u [PLAN.md](PLAN.md), odjeljak 3 "Odluke" (sve donesene 2026-11-09).

---

## 8. Dim kao objekat u sceni ("nevidljiva kutija")

Dim se simulira unutar **nevidljive kutije**: mreže ćelija sa čvrstim zidovima. Sama kutija se ne
crta, vidi se samo dim u njoj. To omogućava da se dim postavi kao objekat gdje god treba, npr. iznad
dimnjaka u jednoj od scena renderera.

**Podjela odgovornosti:**

| Šta | Ko ga zna |
| :--- | :--- |
| Mreža ćelija, polja, fizika, izvor dima unutar kutije | `Solver` (lokalne koordinate kutije, `[0,1]^3`; `SmokeSource` je relativan) |
| Gdje kutija stoji u svijetu (pozicija, rotacija, veličina u svjetskim jedinicama) | `Integration` / scena (Renderer već ima klasu `Transform`) |
| Crtanje dima unutar kutije | `Integration` (ray marching; kutija određuje gdje zraka ulazi i izlazi) |

**Posljedice:**
- `SmokeSolver` ne zna ništa o sceni. Zato ga je lako testirati bez renderera i ponovo koristiti.
- **Jedna kutija = jedna instanca `SmokeSolver`.** Više dimnjaka u sceni znači više nezavisnih instanci
  (moguće jer nema globalnog stanja, odjeljak 5, pravilo 3).
- **Veličina ćelije u svijetu** je `veličina kutije / broj ćelija`. Solver radi u jedinicama ćelije (odluka D4),
  pa se skaliranje na svjetske jedinice radi samo na strani renderera.
- **Izvor dima** se zadaje relativno unutar kutije. Za dimnjak: kutija je iznad otvora, a izvor je pri dnu kutije
  (otvor dimnjaka).
- **Smjer "gore":** solver koristi lokalni +y kao smjer uzgona. Ako se kutija u svijetu rotira, uzgon i dalje
  djeluje duž njenog lokalnog +y. Zato kutije za dimnjake ostaju uspravne, ili se kasnije dodaje parametar smjera
  uzgona. Provjeriti koja osa je "gore" u Rendereru pri M-VIZ.
- **Visina kutije** mora biti dovoljna da dim ne ostane "odrezan" na vrhu (zatvoren vrh, odluka D3). Visinu bira
  scena. Otvoren vrh je moguća kasnija opcija.
