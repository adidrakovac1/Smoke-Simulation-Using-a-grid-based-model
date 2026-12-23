# GPU implementacija (idući dio projekta)

Ovaj folder sadrži **GPU implementaciju** iste simulacije dima (odluke D27 do D30,
[`docs/plan/PLAN.md`](../docs/plan/PLAN.md)). Tehnologija je **OpenGL**:
compute shaderi na Windowsu i Linuxu (4.3+), fragment shaderi na macOS-u (4.1), s istim formulama (odjeljak 3).

> **Status (2026-12-23):** sve faze simulacije rade na GPU-u (G2), poređenje s CPU-om postoji (G3, mjerenja nisu
> završena), a scena kuće i scena dima iz CPU dijela rade s GPU dimom (G4). Pritisak se može
> rješavati i multigridom (D30, odjeljak 6). Provjereno na Macu, na Windowsu još nije.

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
- Iz `Solver/src/` se uzimaju samo `Voxelizer.cpp` i `ObjLoader.cpp`, i to u `smoke_gpu_viz`: to je učitavanje modela
  i priprema prepreka prije simulacije, ne korak simulacije. GPU faze se pišu iznova prema [`MATH.md`](../docs/plan/MATH.md),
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
| 0 | na svakom putu koji računar ima probni shader daje tačno CPU rezultat i `GpuSolver` radi |
| 1 | greška ili pogrešan rezultat (ispis kaže šta) |
| 2 | OpenGL 4.1+ kontekst se ne može napraviti |

Rezultat na računarima:

| Računar | GPU | OpenGL | Rezultat |
| :--- | :--- | :--- | :--- |
| PC-1 (Apple M4, macOS) | Apple M4 | 4.1 | kod 0, put `fragment` (provjereno 2026-12-23) |
| PC-2 (Ryzen 5 5500, Windows) | nije provjereno | nije provjereno | nije pokrenuto |

### Scena kuće s GPU dimom (`smoke_gpu_viz`)

Zaseban build folder, jer se gradi i Renderer (prvi put preuzima njegove biblioteke):

```
cmake -S GPU -B GPU/build-viz -DCMAKE_BUILD_TYPE=Release -DSMOKE_GPU_BUILD_VIZ=ON
cmake --build GPU/build-viz --parallel
./GPU/build-viz/smoke_gpu_viz
```

Na Windowsu se dodaje `-G "MinGW Makefiles"`, a program je `GPU\build-viz\smoke_gpu_viz.exe`. Tipka `1` je kuća, `2`
scena dima; upravljanje je isto kao u CPU verziji. Scene su fajlovi iz `Integration/`, nepromijenjeni: kompajliraju se
uz `viz/include/smoke/SmokeSolver.h`, klasu istog imena koja posao šalje u `GpuSolver`. Zato u logu scene i dalje piše
`CpuParallel, 0 threads`; red `this solver runs on the GPU` kaže šta stvarno radi. Gustina se crta direktno iz teksture
na GPU-u. Izuzetak je panel prozora kuće (D25), koji računa srednju gustinu na CPU-u, pa scena kuće svaki korak
kopira gustinu na CPU samo za te brojeve.

### Poređenje s CPU-om (`smoke_gpu_compare`)

`./GPU/build/smoke_gpu_compare [--koraci N] [--mreza N] [--put compute|fragment]` pokreće četiri scenarija na oba i
ispisuje razliku i vrijeme koraka. Prvi rezultat (PC-1, Apple M4, put `fragment`, 64³, 100 koraka): relativna L1 razlika
gustine je između 2,1e-6 i 2,9e-5. Razlika raste s brojem koraka, jer je strujanje haotično: na mreži kuće
(192x40x152) se poslije 200 koraka i CPU s izvorom promijenjenim za 1e-6 razlikuje od običnog CPU-a isto koliko i GPU
(L1 oko 0,45). Zato se tolerancija mora zadati za mali broj koraka, a ne za dug rad scene.

## 3. Dva puta: compute i fragment (D29)

macOS podržava OpenGL samo do verzije 4.1, a compute shaderi traže 4.3. Zato se ista formula može pokrenuti na
dva načina. Oba se izvršavaju na GPU-u, a program sam bira put prema verziji OpenGL-a:

| Put | Traži | Kako radi | Gdje |
| :--- | :--- | :--- | :--- |
| `compute` | OpenGL 4.3 | compute shader upisuje ćelije sa `imageStore` | Windows, Linux |
| `fragment` | OpenGL 4.1 | izlazna 3D tekstura je cilj crtanja: jedan trougao po z sloju, jedan piksel je jedna ćelija | macOS (radi i na ostalima) |

- **Polje** je 3D tekstura (`src/FieldTexture.h`): brzina u, v, w je jedna `RGBA32F`, gustina i temperatura jedna
  `RG32F`, ostalo `R32F`. Ima ghost sloj: texel (i, j, k) je ćelija (i, j, k) CPU solvera.
- **Formula** se piše jednom, u `shaders/<naziv>.glsl`, kao funkcija `vec4 cellValue(ivec3 c)`.
- **Omotač** (`wrap_compute.glsl` ili `wrap_fragment.glsl`) ispred nje stavlja `src/GridKernel.h`.
- **Ghost sloj** upisuje isti prolaz: ghost ćelija je vrijednost najbliže unutrašnje ćelije, s predznakom zida
  (`shaders/grid.glsl`). To daje isto što i `setBoundary` na CPU-u.
- Izlaz ne smije biti i ulaz istog prolaza: koriste se dvije teksture koje se zamijene.

Metal i CUDA se ne koriste ([`metal/README.md`](metal/README.md)).

## 4. Plan rada

| Korak | Šta | Kriterij završetka | Status |
| :--- | :--- | :--- | :--- |
| **G0** | `smoke_gpu_check`: OpenGL kontekst bez prozora, probni shader na svakom dostupnom putu, poređenje s CPU-om | kod 0 na Macu i na Windowsu | na Macu prolazi; na Windowsu nije pokrenuto, pa put `compute` još nije potvrđen |
| **G1** | kostur `GpuSolver`: polja kao 3D teksture (D29), `reset`, `resize`, `density()` | gustina je nula poslije `reset` | urađeno; provjera je dio `smoke_gpu_check` |
| **G2** | sve faze kao `GridKernel` formule, redoslijedom iz MATH.md, odjeljak 2, s preprekama; vrijeme svake faze preko `GL_TIME_ELAPSED` u `StepTimings` | rezultat blizu CPU reference (G3) | urađeno (put `fragment` provjeren, `compute` nije pokrenut) |
| **G3** | `smoke_gpu_compare`: isti scenarij na CPU-u i GPU-u, razlika i ubrzanje S po pravilima iz OPTIMIZATION.md | tolerancija dogovorena i izmjerena, unosi u PERF_LOG.md i `perf/results.csv` | program radi; tolerancija i mjerenja po protokolu nisu urađeni |
| **G4** | vizualizacija GPU verzije kao zaseban program (`GPU/viz`) sa scenama iz `Integration/` | kuća s GPU dimom radi, CPU vizualizacija nepromijenjena | urađeno na Macu; na Windowsu nije pokrenuto |
| **G5** | složenija GPU verzija, da se pokaže brzina GPU-a (odjeljak 5) | svaka izmjena posebno izmjerena | multigrid urađen (D30, odjeljak 6); konjugirani gradijent je sljedeći |

Napomene:

- **G3.** CPU referenca se linka iz `Solver/` preko `add_subdirectory` u build folder GPU-a, s isključenim
  CPU programima i testovima. Fajlovi u `Solver/` ostaju isti. Mjeri se i ubrzanje samog koraka i
  ubrzanje s kopijom gustine GPU → CPU, jer je kopija stvarni trošak za vizualizaciju.
- Izmjene u `Integration/` za CPU automatski ulaze i u GPU vizualizaciju (G4). Ako neka izmjena sruši GPU
  build, popravlja se u `GPU/`.

## 5. Složenija GPU verzija (G5)

GPU pokazuje brzinu tek kad ima dovoljno posla. Na 64³ (262 144 ćelija) cijena pokretanja shadera i kopiranja
može pojesti dobitak. Gdje tačno GPU počne pobjeđivati CPU: `TODO(measure)` u G3. Plan za G5, svaka stavka kao
posebna izmjena s mjerenjem:

- **veće mreže:** 128³ i 256³. Memorija: sada 17 `float` vrijednosti i jedan bajt po ćeliji, 128³ oko 152 MB
  i 256³ oko 1,2 GB (računato, nije izmjereno);
- **optimizacije bez promjene metode:** veličina radne grupe, `shared` memorija (tiling) za Jacobi i
  divergenciju (samo put `compute`), hardverska interpolacija 3D tekstura za advekciju, manje barijera, red-black Gauss-Seidel
  (D20) na GPU-u;
- **zahtjevnije metode** (mijenjaju rezultat, pa traže odluku tima, kao D15, D19 i D20): multigrid za
  tačniju projekciju (**urađeno**, D30, odjeljak 6), konjugirani gradijent (sljedeće), MacCormack ili BFECC advekcija, više izvora dima ili više
  kutija odjednom.

## 6. Multigrid za pritisak (D30)

**Problem.** Jacobi i red-black u jednoj iteraciji prenesu informaciju samo do susjedne ćelije. Grešku koja se
mijenja od ćelije do ćelije uklone brzo, a grešku koja se proteže preko cijele prostorije vrlo sporo. Što je
mreža veća, to je gore.

**Ideja.** Na mreži s dvostruko većim ćelijama ista greška je duplo kraća, pa je i tu lako ukloniti. Izvori:
[Glimberg09] (dim na kolociranoj mreži, prepreke na grubim nivoima) i [Goodnight03] (multigrid u fragment
shaderima), oba u [`docs/GPU_literatura/`](../docs/GPU_literatura/README.md).

**Jedan V-ciklus** (`src/Multigrid.cpp`):

| Korak | Šta radi | Shader |
| :--- | :--- | :--- |
| 1. ostatak | koliko jednačina još nije zadovoljena: r = div − laplasijan(p) | `mg_residual_fine`, `mg_residual` |
| 2. restrikcija | 8 finih ćelija postaje jedna gruba; desna strana je srednji ostatak puta 4, jer je h duplo veće | `mg_restrict` |
| 3. grubi nivo | isto to, rekurzivno, dok nijedna osa nema više od 4 ćelije | `mg_smooth`, `mg_balance` |
| 4. korekcija | rješenje grubog nivoa se interpolira i doda na p | `mg_correct` |
| 5. zaglađivanje | red-black iteracije uklone kratke greške nastale interpolacijom | `mg_smooth_fine`, `mg_smooth` |

Najfiniji nivo rješava istu jednačinu kao Jacobi i SOR, s istim pravilom za prepreke.

**Zidovi na grubim nivoima.** Gruba ćelija može biti pola zid, pola zrak. [Glimberg09] je tada cijelu proglasi zidom.
Mi za svaku stranu ćelije čuvamo koliki je dio otvoren, od 0 do 1 (`mg_faces`, `mg_coarsen_faces`): zid ostaje
zatvoren na svakom nivou, a vrata i prozori ostaju djelimično otvoreni. Ta razlika je naš izbor, nije iz rada.

**Šta je mjerenje pokazalo usput.** Prva verzija je na najfinijem nivou koristila `pressure.glsl`. U kući je greška stala
na 31% početne. Taj shader (kao i CPU red-black) mijenja i ćelije unutar zida, pa crni prolaz uz zid čita pogrešnu
vrijednost. `mg_smooth_fine.glsl` ih ne dira i greška dalje pada. Isti zastoj ima SOR u kući (oko 9% početne greške).

**Postavke** (`include/smokegpu/PressureSettings.h`) su izabrane mjerenjem na 64³, 128³ i kući: 2 ciklusa, V(0,2),
omega 1,15, 4 iteracije na najgrubljem nivou.

**Rezultat** (PC-1, put `fragment`, isti ulaz, start od p = 0; greška je rms ostatka prema početnom; detalji i ograde
u [PERF_LOG.md](../docs/plan/PERF_LOG.md), odjeljak 10):

| Mreža | SOR 1,5, 6 iteracija | Jacobi, 40 | Jacobi, 320 | multigrid, 1 ciklus | multigrid, 2 ciklusa |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 64³ | 25%, 2,5 ms | 7,5%, 6,1 ms | 2,2%, 44,2 ms | 9,3%, 5,9 ms | 0,7%, 10,7 ms |
| 128³ | 68%, 9,5 ms | 21%, 19,9 ms | 9,8%, 239,4 ms | 10%, 11,3 ms | 1,3%, 17,4 ms |
| 192³ | 100%, 27,4 ms | 31%, 83,8 ms | 19%, 752,6 ms | 12%, 21,2 ms | 1,8%, 46,9 ms |
| kuća 192x40x152 | 29%, 6,7 ms | 9,3%, 30,4 ms | 2,1%, 258,3 ms | 15%, 12,4 ms | 1,7%, 17,8 ms |

- Bez prepreka u prva četiri ciklusa greška po ciklusu padne oko 6 do 13 puta, približno jednako na 64³, 128³ i 192³. To je
  glavno svojstvo multigrida.
- U kući prva dva ciklusa rade dobro, a poslije trećeg greška pada sporije (oko 1,2 do 1,4 puta po ciklusu).
- **Scena kuće nije brža.** SOR sa 6 iteracija je kraći od 2 V-ciklusa, samo manje tačan. Okvir s multigridom traje
  oko 48 ms, sa SOR-om oko 39 ms (po dva pokretanja od 300 okvira, nije po protokolu). Divergencija poslije
  projekcije je ista (rms oko 0,58 u oba slučaja, 1500 koraka), jer je na kolociranoj mreži ograničava sama mreža
  (MATH.md, odjeljak 5). Dobitak je tačan pritisak za malo vremena na velikim mrežama, a ne više FPS u kući.

**Pokretanje.** `smoke_gpu_pressure [--scena kutija|kuca] [--mreza N] [--ponavljanja N]` ispisuje grešku i vrijeme
za sve metode. U `smoke_gpu_viz` se metoda bira u prozoru "GPU pritisak"; multigrid je zadan, a
`SMOKE_GPU_PRESSURE=scena` kreće s metodom iz panela scene. U `GpuSolver` je zadana metoda iz `SmokeParams`, da
poređenje s CPU-om ostane isto. CPU nema multigrid, pa se on provjerava preko ostatka (`smoke_gpu_check`).

## 7. Otvorena pitanja (odlučuje tim)

1. **Tolerancija** pri poređenju s CPU referencom (VERIFICATION.md, odjeljak 3, tačka 5: za GPU se očekuje
   veća tolerancija). Upisuje se poslije prvog mjerenja u G3.
2. **Na kojim računarima se mjeri.** Put `compute` traži računar s OpenGL 4.3, a Mac (PC-1) ga
   nema. S se računa prema CPU-u na istom računaru. Otisak GPU-a dodati u
   PERF_LOG.md, odjeljak 1.

## 8. Struktura foldera

```
GPU/
  CMakeLists.txt            zaseban projekat (SmokeGpu), ne dodaje se u CPU build
  include/smokegpu/         javni interfejs: GpuSolver, GpuContext, PressureSettings
  src/                      GpuSolver, Multigrid, GpuContext, FieldTexture, GridKernel, StageTimer, GlStateGuard
  shaders/                  formule i omotači (GLSL), čitaju se u toku rada
  apps/gpu_check/           smoke_gpu_check (G0)
  apps/gpu_compare/         smoke_gpu_compare (G3)
  apps/gpu_pressure/        smoke_gpu_pressure (G5): greška prema vremenu za rješavače pritiska
  viz/                      smoke_gpu_viz (G4): zamjene za dva headera i main.cpp
  metal/                    bilješka zašto se Metal ne koristi (D29)
```
