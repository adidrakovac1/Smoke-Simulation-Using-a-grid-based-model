# GPU implementacija (idući dio projekta)

Ovaj folder sadrži **GPU implementaciju** iste simulacije dima (odluke D27 i D28,
[`docs/plan/PLAN.md`](../docs/plan/PLAN.md)). Tehnologija je **OpenGL 4.3 compute shaderi**.

> **Status:** urađeni su G0 (provjera računara) i G1 (kostur `GpuSolver`, polja na GPU-u). Faze simulacije
> (G2) još nisu napisane. Plan je ispod, u odjeljku 4.

## 1. Pravila: GPU je potpuno odvojen od CPU dijela (D28)

- **Ništa u `Solver/`, `Integration/` i `Renderer/` se ne mijenja zbog GPU-a.** CPU implementacija je
  referenca. Njena kopija je i na grani `cpu-implementacija`, za slučaj da je neko slučajno promijeni na `main`.
- **CPU i GPU verzija se grade i pokreću odvojeno.** GPU ima svoj `CMakeLists.txt` i svoj build folder
  (`GPU/build`). Nema biranja CPU/GPU unutar istog programa i nema `Backend::Gpu` u `SolverConfig`.
- Iz CPU dijela GPU **samo čita**:
  - javne headere `Solver/include/smoke/` (`GridSize`, `SmokeParams`, `DensityView`, `StepTimings`...), da
    bi obje verzije simulirale isto i izvještavale isto;
  - `Renderer/external/glad` (OpenGL loader), koji se kompajlira po putanji;
  - kasnije (G3) biblioteku `smoke_solver` kao **referencu** za poređenje i mjerenje, u zasebnom programu.
- Fajlovi iz `Solver/src/` se ne uključuju: GPU faze se pišu iznova prema [`MATH.md`](../docs/plan/MATH.md),
  istim redoslijedom.
- GPU klasa se zove `smoke::gpu::GpuSolver` (ne `SmokeSolver`), da bi CPU referenca i GPU verzija mogle biti
  u istom programu za poređenje.

## 2. Gradnja i pokretanje

Windows (MSYS2 MinGW, kao CPU dio):

```
cmake -S GPU -B GPU/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build GPU/build --parallel
GPU\build\smoke_gpu_check.exe
```

Linux i macOS: isto, bez `-G "MinGW Makefiles"`. CMake preuzima GLFW 3.4, istu verziju koju koristi Renderer.
Ako Renderer već ima `Renderer/build/_deps/glfw-src`, preuzimanje se može preskočiti s
`-DFETCHCONTENT_SOURCE_DIR_GLFW=<put>/Renderer/build/_deps/glfw-src`.

`smoke_gpu_check` (G0) pokaže da li računar može pokrenuti GPU dio:

| Izlazni kod | Značenje |
| ---: | :--- |
| 0 | OpenGL 4.3+ postoji, probni compute shader daje tačno CPU rezultat, `GpuSolver` radi |
| 1 | greška ili pogrešan rezultat (ispis kaže šta) |
| 2 | nema OpenGL 4.3 (compute shadera) na ovom računaru, npr. macOS |

Rezultat na računarima:

| Računar | GPU | OpenGL | Rezultat |
| :--- | :--- | :--- | :--- |
| PC-1 (Apple M4, macOS) | Apple M4 | 4.1 | kod 2: nema compute shadera (provjereno 2026-12-16) |
| PC-2 (Ryzen 5 5500, Windows) | nije provjereno | nije provjereno | nije pokrenuto |

## 3. macOS i Metal: PROVJERITI

macOS podržava OpenGL samo do verzije 4.1, a compute shaderi traže 4.3. Zato OpenGL GPU verzija **ne radi
na Macu**. Na Macu se GPU dio gradi, ali `smoke_gpu_check` vraća kod 2.

Moguća Mac verzija preko **Metala** je otvoreno pitanje i ostavljeno joj je mjesto u
[`metal/README.md`](metal/README.md). **PROVJERITI** prije bilo kakvog koda: da li tim to želi, koliko posla
traži i kako bi se mjerenja s Metala poredila s OpenGL mjerenjima na drugom računaru.

## 4. Plan rada

| Korak | Šta | Kriterij završetka | Status |
| :--- | :--- | :--- | :--- |
| **G0** | `smoke_gpu_check`: OpenGL kontekst bez prozora, probni compute shader, poređenje s CPU-om | kod 0 na računaru s OpenGL 4.3 | urađeno; na Macu kod 2, na Windowsu nije pokrenuto |
| **G1** | kostur `GpuSolver`: 17 polja kao shader storage buffers, `reset`, `resize`, `density()` (kopija GPU → CPU) | gustina je nula poslije `reset`, mreža ispravna | urađeno; provjera je dio `smoke_gpu_check` |
| **G2** | faze kao compute shaderi, redoslijedom iz MATH.md, odjeljak 2: izvor, sile (uzgon, vorticity, ventilatori), advekcija brzine, projekcija (Jacobi), advekcija gustoće i temperature, rubni uslovi, prepreke (`ObstacleGrid`); vrijeme svake faze preko `GL_TIME_ELAPSED` u `StepTimings` | rezultat blizu CPU reference (G3) | nije počelo |
| **G3** | `smoke_gpu_bench`: isti scenarij kao `smoke_bench --verify` (64³, 100 koraka); poređenje s CPU referencom i mjerenje ubrzanja S po pravilima iz OPTIMIZATION.md | tolerancija dogovorena i izmjerena, unosi u PERF_LOG.md i `perf/results.csv` | nije počelo |
| **G4** | vizualizacija GPU verzije kao zaseban program (`GPU/viz`): RendererLib i isti `.cpp` fajlovi iz `Integration/src`, kompajlirani uz GPU-ov `smoke/SmokeSolver.h` koji poziva `GpuSolver` | kuća s GPU dimom radi, CPU vizualizacija nepromijenjena | nije počelo |
| **G5** | složenija GPU verzija, da se pokaže brzina GPU-a (odjeljak 5) | svaka izmjena posebno izmjerena | nije počelo |

Napomene:

- **G3.** CPU referenca se linka iz `Solver/` preko `add_subdirectory` u build folder GPU-a, s isključenim
  CPU programima i testovima. Fajlovi u `Solver/` ostaju isti. Mjeri se i ubrzanje samog koraka i
  ubrzanje s kopijom gustine GPU → CPU, jer je kopija stvarni trošak za vizualizaciju.
- **G4.** Prvo treba provjeriti da li se `RendererLib` može izgraditi iz `GPU/` (zavisnosti iz
  `Renderer/CMakeLists.txt` se ponove u GPU CMake-u). Ako gustina kasnije treba ostati na GPU-u bez
  kopiranja (direktno u 3D teksturu), fajlovi iz `Integration/` koje treba mijenjati se **kopiraju u
  `GPU/viz`** i mijenjaju tamo, nikad u `Integration/`.
- Izmjene u `Integration/` za CPU automatski ulaze i u GPU vizualizaciju (G4). Ako neka izmjena sruši GPU
  build, popravlja se u `GPU/`.

## 5. Složenija GPU verzija (G5)

GPU pokazuje brzinu tek kad ima dovoljno posla. Na 64³ (262 144 ćelija) cijena pokretanja shadera i kopiranja
može pojesti dobitak. Gdje tačno GPU počne pobjeđivati CPU: `TODO(measure)` u G3. Plan za G5, svaka stavka kao
posebna izmjena s mjerenjem:

- **veće mreže:** 128³ i 256³. Memorija sa 17 polja tipa `float`: 128³ oko 143 MB, 256³ oko 1,1 GB
  (računato, nije izmjereno);
- **optimizacije bez promjene metode:** veličina radne grupe, `shared` memorija (tiling) za Jacobi i
  divergenciju, 3D teksture s hardverskom interpolacijom za advekciju, manje barijera, red-black Gauss-Seidel
  (D20) na GPU-u;
- **zahtjevnije metode** (mijenjaju rezultat, pa traže odluku tima, kao D15, D19 i D20): više Jacobi
  iteracija ili multigrid za tačniju projekciju, MacCormack ili BFECC advekcija, više izvora dima ili više
  kutija odjednom.

## 6. Otvorena pitanja (odlučuje tim)

1. **Tolerancija** pri poređenju s CPU referencom (VERIFICATION.md, odjeljak 3, tačka 5: za GPU se očekuje
   veća tolerancija). Upisuje se poslije prvog mjerenja u G3.
2. **Na kojim računarima se mjeri.** Treba računar s OpenGL 4.3, a Mac (PC-1) ga nema. Otisak GPU-a dodati u
   PERF_LOG.md, odjeljak 1.
3. **Metal za macOS** (odjeljak 3): PROVJERITI.

## 7. Struktura foldera

```
GPU/
  CMakeLists.txt            zaseban projekat (SmokeGpu), ne dodaje se u CPU build
  include/smokegpu/         javni interfejs: GpuSolver, GpuContext
  src/                      GpuSolver, GpuContext (OpenGL kontekst bez prozora), ComputeProgram
  shaders/                  compute shaderi (.comp), čitaju se u toku rada
  apps/gpu_check/           smoke_gpu_check (G0)
  metal/                    mjesto za moguću Metal verziju (PROVJERITI)
```
