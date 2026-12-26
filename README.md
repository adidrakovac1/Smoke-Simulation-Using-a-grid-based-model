# Smoke-Simulation-Using-a-grid-based-model

3D simulacija dima na mreži ćelija (Eulerov pristup) u C++-u, projekat za predmet
**Paralelni računarski sistemi** (ETF Sarajevo). Prvo serijska verzija, pa ubrzanje (vektorizacija, OpenMP niti)
uz mjerenje šta je koja tehnika donijela, i na kraju prikaz dima u OpenGL rendereru.

**Tim:** Ermin Hadžić, Ajdin Đinalić, Adi Drakovac.

> **Ovo je CPU implementacija projekta.** Idući dio projekta je GPU implementacija iste simulacije dima.

![Dim na 64³](docs/plan/img/mviz_64.png)

## Sadržaj

- [Slike](#slike)
- [Izvještaj o profilu: `report_v2.html`](#izvještaj-o-profilu-report_v2html)
- [Struktura](#struktura)
- [Šta se gradi](#šta-se-gradi)
- [Windows (MSYS2 MinGW)](#windows-msys2-mingw)
- [macOS](#macos)
- [Linux](#linux)
- [Poslije gradnje: šta pokrenuti](#poslije-gradnje-šta-pokrenuti)
- [Česti problemi](#česti-problemi)
- [Status i dokumenti](#status-i-dokumenti)

## Slike

Scena kuće (D22 do D25, [`Integration/README.md`](Integration/README.md#scena-kuće-d22)): jedna kutija solvera je
cijela unutrašnjost kuće, a namještaj, zidovi i ventilatori su prepreke u njoj. Slike su snimljene na macOS-u
(Apple M4) režimom provjere bez ruku (`SMOKE_SCENE_SHOT_INDEX=6`). Lijevi panel Renderera je odrezan.

| | |
| :---: | :---: |
| ![Dim u sobi](docs/plan/img/house_soba.png) | ![Kuća odozgo](docs/plan/img/house_odozgo.png) |
| **Pogled iz sobe:** stub dima se diže od izvora i skuplja pod plafonom. | **Odozgo** (plafon sakriven): dim se širi kroz vrata u susjedne sobe. |
| ![Dim izlazi kroz prozor](docs/plan/img/house_prozor.png) | ![Ventilator](docs/plan/img/house_ventilator.png) |
| **Prozor** (D23, D25): ventilator je usmjeren prema otvorenom prozoru, a dim izlazi van (`SMOKE_HOUSE_WINDOW=1`). | **Ventilator** (D22): prozirni konus pokazuje kuda gura zrak, i dim se razvlači za njim (`SMOKE_HOUSE_FAN=1`). |

### Panel dima u sceni kuće

Otvara se dugmetom **Smoke** u gornjoj traci. Gornji dio panela je uvijek vidljiv i ima ove kontrole:
- dim uključen, Pauza, Jedan korak i Reset;
- veličina ćelije (0.10, 0.075 ili 0.06 m), pogledi iz sobe, odozgo i na prozor, plafon i otvoreni prozori;
- gustina u sobi, otvoru i vani za izabrani prozor;
- blijeđenje dima (D25).

Ispod toga je pet kartica:

| | |
| :---: | :---: |
| ![Namještaj](docs/plan/img/ui_namjestaj.png) | ![Izvori](docs/plan/img/ui_izvori.png) |
| **Namještaj:** izbor modela i „Dodaj”, ili vlastiti `.obj` u metrima; brzina vuče (predmet koji vučeš gura dim); popis postavljenih predmeta; otpor i filter poroznog namještaja. | **Izvori:** 1 do 8 izvora; za svaki uključen, pozicija, radijus, meki rub, gustina/s, temperatura/s i tajmer (D24). |
| ![Ventilatori](docs/plan/img/ui_ventilatori.png) | ![Simulacija](docs/plan/img/ui_simulacija.png) |
| **Ventilatori:** 0 do 8 ventilatora i prikaz dometa (plavi konus). Konus je mlaz: zrak u njemu se tjera na zadanu brzinu, a kroz zid ne puše. | **Simulacija:** `dt`, broj iteracija pritiska K, rješavač (Jacobi ili red-black SOR) i ω, topli start, vrtloženje ε, uzgon α i β; broj ćelija prepreka i **vrijeme svake faze koraka u ms**. |
| ![Prikaz](docs/plan/img/ui_prikaz.png) | |
| **Prikaz** (ne mijenja fiziku): gotovi izgledi (svijetli dim, tamni dim, bijela para), gustina prikaza σ, koraci zrake i prema svjetlu, sjena, ambijent, boja dima, jitter, okvir kutije, zaklanjanje. | |

Dim na 64³ (M-VIZ) je na vrhu stranice. Prepreke iz `.obj` fajlova (M-OBS) su na slikama `docs/plan/img/mobs_*.png`.

## Izvještaj o profilu: `report_v2.html`

[`perf/uprof/report_v2.html`](perf/uprof/report_v2.html) je jedan samostalan HTML fajl (oko 16 MB, bez interneta i
bez servera). U njemu su sva mjerenja i profili solvera iz AMD uProf-a, za sve verzije od naivne M3 do finalne
OpenMP verzije (D26). Pravi ga skripta `tools/uprof_report.py` iz sesija u `perf/uprof/`.

**Kako ga otvoriti:**
- **u pregledniku, bez preuzimanja:**
  [raw.githack.com/.../report_v2.html](https://raw.githack.com/adidrakovac1/Smoke-Simulation-Using-a-grid-based-model/main/perf/uprof/report_v2.html)
  (prikazuje verziju s grane `main`). GitHub sam HTML ne prikazuje, nego samo izvorni kod;
- **lokalno:** dvoklik na fajl, ili `open perf/uprof/report_v2.html` (macOS),
  `start perf\uprof\report_v2.html` (Windows), `xdg-open perf/uprof/report_v2.html` (Linux).

**Šta je u njemu (kartice na vrhu):**

| Kartica | Šta pokazuje |
| :--- | :--- |
| Ocjena | Ocjena svake verzije i kako je dobijena. |
| Testovi kroz sva tri nivoa | Ista mjerenja za naivnu M3, M3 s auto-vektorizacijom i finalnu verziju; stare verzije uz finalnu na 64³ i 128³. |
| Korištenje SIMD i OMP | Dokaz vektorizacije, tj. širina instrukcija po funkciji. Za OMP: vrijeme po fazama koraka, skaliranje s brojem niti i s veličinom mreže, hardverski brojači, kvalitet rješenja pritiska. |
| Poređenje verzija | Verzije jedna do druge: po fazama koraka, koliko brojeva obradi jedna instrukcija, brojači procesora, najvrelije funkcije. |
| Sažetak | Sažetak mjerenja, najvrelije funkcije i udio faza koraka za izabranu sesiju. |
| Hotspots | Gdje ide vrijeme: mapa faza → funkcija i tabela koja se sortira (klik na red otvara instrukcije). |
| Mikroarhitektura | Zašto je neko mjesto sporo (hardverski brojači po funkciji). |
| Keš i memorija | Ponašanje keša i memorije, po funkcijama. |
| Instrukcije | Asembler jedne funkcije sa uzorcima po instrukciji. |
| Sve sesije | Udio faza za svaku sesiju i popis svih sesija. |
| O mjerenju | Kako čitati izvještaj, računar, gradnja i profiler. Tu je i službeno izmjereno ubrzanje po protokolu D10. |

Starija verzija s profilima samo serijskih verzija (do 2026-11-15) je `perf/uprof/report_v1.html`. Brojevi i
zaključci su opisani u [`docs/plan/PROFILE.md`](docs/plan/PROFILE.md) i [`docs/plan/PERF_LOG.md`](docs/plan/PERF_LOG.md).

## Struktura

| Folder | Šta je |
| :--- | :--- |
| `Solver/` | **Naš kod, CPU implementacija**: simulacija dima. Samostalan CMake projekat, bez OpenGL-a; gradi se bez renderera i bez interneta. [`Solver/README.md`](Solver/README.md) |
| `GPU/` | GPU implementacija iste simulacije (OpenGL: compute shaderi, na macOS-u fragment shaderi; odluke D28 i D29), idući dio projekta. Zaseban CMake projekat, gradi se i pokreće odvojeno od CPU dijela; sve faze simulacije rade na GPU-u, a scena kuće ima GPU verziju (`smoke_gpu_viz`). [`GPU/README.md`](GPU/README.md) |
| `Integration/` | Spoj Solvera i Renderera: ray marching dima, prepreke iz `.obj` fajlova, scena kuće. [`Integration/README.md`](Integration/README.md) |
| `Renderer/` | OpenGL forward renderer prethodnog tima (tuđi kod; mijenja se samo po popisu u `docs/plan/ARCHITECTURE.md`, odjeljak 6). [`Renderer/README.md`](Renderer/README.md) |
| `docs/` | Literatura (`CPU_literatura/`, `GPU_literatura/`), Windows uputstvo, prezentacija i planovi u [`docs/plan/`](docs/plan/README.md). |
| `perf/` | Mjerenja: `results.csv`, runde, uProf izvještaji (`perf/uprof/report_v2.html`). |
| `tools/` | Python skripte: modeli kuće i testnih prepreka, uProf izvještaji. |

## Šta se gradi

Postoje **dvije odvojene gradnje** CPU dijela (ispod). GPU dio je **treća, potpuno odvojena gradnja**:
`cmake -S GPU -B GPU/build`, pa `GPU/build/smoke_gpu_check` provjeri da li računar može pokrenuti GPU dio
(OpenGL 4.3 na Windowsu i Linuxu, 4.1 na macOS-u). Uputstvo: [`GPU/README.md`](GPU/README.md), odjeljak 2.

| Gradnja | Komanda (`-S`) | Šta daje | Treba li internet |
| :--- | :--- | :--- | :--- |
| **Solver** | `cmake -S Solver -B Solver/build` | konzolni programi `smoke_cli`, `smoke_tests`, `smoke_bench`, `smoke_demo`, `smoke_lab`, `smoke_prof` | ne |
| **Vizualizacija** | `cmake -S Renderer -B Renderer/build` | `TestApp`: renderer sa scenama dima (Solver i `Integration/` se grade unutar nje) | da, samo pri **prvoj** konfiguraciji (CMake preuzima GLFW, GLM, ImGui, Assimp, stb...) |

Zajednička pravila za sve sisteme:

- **Putanja projekta ne smije imati razmake** (npr. `C:\Projekti\Smoke`, ne `C:\Moji Projekti\Smoke`).
- Sve komande se kucaju iz **korijena repozitorija**, osim gdje piše `cd Renderer`.
- Gradnja je uvijek **Release** (Solver je i bez opcije Release; za Renderer se navodi `-DCMAKE_BUILD_TYPE=Release`).
- Referentna gradnja je bez `-ffast-math` i bez `-march=native` (CMake to već poštuje, ne dodavati ručno).
- Potrebno: CMake 3.26+ (Solver sam traži 3.20+), kompajler s C++20 i git. Provjereni kompajleri: g++ iz MSYS2
  UCRT64 (PC-2) i AppleClang 21 (macOS).
- Vizualizacija traži grafičku karticu s OpenGL-om 4.1 ili novijim (4.6 preporučeno; macOS ima najviše 4.1).

---

## Windows (MSYS2 MinGW)

Detaljno uputstvo sa slikama: [`docs/Windows_Setup_Uputstvo.pdf`](docs/Windows_Setup_Uputstvo.pdf). Ukratko:

> **Važno: gdje se kucaju komande.**
> - Komande za gradnju i pokretanje u koracima 2 i 3 su napisane za **PowerShell ili `cmd`**: putanje s `\`, npr.
>   `Solver\build\smoke_tests.exe`. Prije toga `C:\msys64\ucrt64\bin` mora biti u `PATH`-u (korak 1.3).
> - **MSYS2 UCRT64 terminal** (bash) služi samo za instalaciju alata (korak 1.2). Ako se i gradi i pokreće iz
>   njega, putanje se pišu s **`/`**, npr. `./Solver/build/smoke_tests.exe` i `./build/test-app/TestApp.exe`,
>   jer bash briše znak `\`, pa komanda s `\` javi da program ne postoji.
> - **Vizualizacija (`TestApp.exe`) treba MSYS2 u `PATH`-u i kad se pokreće.** Solver programi su statički
>   povezani i rade bilo gdje, ali `TestApp.exe` nije. Bez `C:\msys64\ucrt64\bin` u `PATH`-u, npr. pri pokretanju
>   dvoklikom, javi da nedostaje DLL (npr. `libstdc++-6.dll`). Najlakše je pokretati ga preko `Renderer\run.bat`,
>   koji sam doda `PATH`.

### 1. Alati

1. Instalirati [MSYS2](https://www.msys2.org/) u `C:\msys64`.
2. Otvoriti **MSYS2 UCRT64** terminal i instalirati kompajler, CMake, make i git:

   ```bash
   pacman -Syu
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
                      mingw-w64-ucrt-x86_64-make mingw-w64-ucrt-x86_64-libgomp git
   ```

   `libgomp` je OpenMP runtime za niti (odluka D26); povezuje se statički, pa ga gotovi programi ne traže.
3. Ako se radi iz PowerShella ili `cmd`-a, dodati `C:\msys64\ucrt64\bin` u `PATH` i provjeriti:

   ```
   g++ --version
   mingw32-make --version
   cmake --version
   ```

### 2. Solver (konzola)

```
cmake -S Solver -B Solver/build -G "MinGW Makefiles"
cmake --build Solver/build --parallel
Solver\build\smoke_tests.exe
Solver\build\smoke_cli.exe --grid 64
```

U ispisu konfiguracije treba pisati `smoke_solver: AVX2 kernels built (run-time check)` i
`smoke_solver: OpenMP ... (threads)`. Programi su statički povezani, pa rade i na računaru bez MSYS2 u `PATH`-u.

### 3. Vizualizacija (Renderer + dim)

Prva gradnja (preuzima biblioteke, traje nekoliko minuta):

```
cmake -S Renderer -B Renderer/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build Renderer/build --parallel
cd Renderer
build\test-app\TestApp.exe
```

Svaka **sljedeća** konfiguracija s opcijom koja koristi već preuzete biblioteke (bez nje CMake pokušava osvježiti
`stb` s grane `master` i zna pasti na git konfliktu):

```
cmake -S Renderer -B Renderer/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON
```

`TestApp.exe` se pokreće **iz foldera `Renderer/`** (shaderi i `config/settings.json` se traže relativno od
radnog foldera). Umjesto ručnih komandi može i `Renderer\build.bat` (gradi u `Renderer\build-short` i pokreće) te
`Renderer\run.bat` (samo pokreće); obje skripte same dodaju `C:\msys64\ucrt64\bin` u `PATH`. Za razliku od
Solver programa, `TestApp.exe` **nije** statički povezan: pokrenut bez MSYS2 u `PATH`-u (npr. dvoklikom) javi da
nedostaje `libstdc++-6.dll` ili sličan DLL. Zato ga je najsigurnije pokretati preko `run.bat`.

---

## macOS

Provjereno na Apple Silicon (AppleClang). AVX2 jezgra se na ARM-u ne grade (CMake to sam preskače).

### 1. Alati

```bash
xcode-select --install          # AppleClang, make, git
brew install cmake              # Homebrew: https://brew.sh
brew install libomp             # opcionalno: OpenMP niti (vidi ispod)
```

### 2. Solver (konzola)

```bash
cmake -S Solver -B Solver/build -DCMAKE_BUILD_TYPE=Release
cmake --build Solver/build --parallel
./Solver/build/smoke_tests
./Solver/build/smoke_cli --grid 64
```

**OpenMP na macOS-u.** AppleClang nema OpenMP, a CMake ne nađe Homebrewov `libomp` sam od sebe (ni s
`OpenMP_ROOT`). Bez njega se Solver svejedno gradi, ali `CpuParallel` radi na **jednoj niti** (u konfiguraciji piše
`smoke_solver: no OpenMP: CpuParallel runs on one thread`). Da bi niti radile, putanje se daju ručno, u **novi**
build folder (ili poslije brisanja starog):

```bash
LIBOMP=$(brew --prefix libomp)
cmake -S Solver -B Solver/build -DCMAKE_BUILD_TYPE=Release \
  -DOpenMP_CXX_FLAGS="-Xclang -fopenmp -I$LIBOMP/include" \
  -DOpenMP_CXX_LIB_NAMES=omp -DOpenMP_omp_LIBRARY=$LIBOMP/lib/libomp.dylib
```

Iste tri `-DOpenMP_...` opcije važe i za gradnju Renderera ispod. Napomena: `brew --prefix libomp` ispiše putanju
i kad paket **nije** instaliran, pa prvo provjeriti `ls $(brew --prefix libomp)/include/omp.h`.

**Poznato na macOS-u (2026-12-13, bez OpenMP-a):** `smoke_tests` prijavi 85 od 87 testova kao prošle. Padaju:
- *"the default solver still gives the PC-2 reference"*: test poredi s referencom snimljenom na PC-2 (Windows,
  g++, x86). Na ARM-u i AppleClangu razlika je 1.4·10⁻⁴, a prag je 10⁻⁴. Referenca zavisi od računara i
  kompajlera ([`docs/plan/VERIFICATION.md`](docs/plan/VERIFICATION.md), odjeljak 3); za ovaj Mac je snimljena
  `Solver/reference/serial_64_100steps_pc1.bin`.
- *"parallel backend matches serial bit for bit"*: bez OpenMP-a ima samo jednu nit, a test traži 2, 3 i 5.

### 3. Vizualizacija (Renderer + dim)

```bash
cmake -S Renderer -B Renderer/build -DCMAKE_BUILD_TYPE=Release
cmake --build Renderer/build --parallel
cd Renderer && ./run.sh          # ili ./build/test-app/TestApp
```

Poslije prve gradnje dodati `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` (kao na Windowsu). Može i `cd Renderer && ./build.sh`
(gradi i pokreće). Na macOS-u `TestApp` sam pronađe folder `Renderer/` (može se pokrenuti i dvoklikom iz Findera).
Renderer na macOS-u koristi OpenGL 4.1 i ima izmjene za Retina ekran, sve iza `#ifdef __APPLE__`; ograničenja su u
[`Integration/README.md`](Integration/README.md#macos).

---

## Linux

Komande slijede Rendererov [`Renderer/docs/setup.md`](Renderer/docs/setup.md) (Ubuntu/Debian; za Arch i Fedora
tamo su ekvivalenti). Na Linuxu ih tim nije provjeravao na svom računaru.

### 1. Alati

```bash
sudo apt update && sudo apt install \
  cmake build-essential git ninja-build pkg-config \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  libgl1-mesa-dev libwayland-dev wayland-protocols libxkbcommon-dev
```

Za samo Solver dovoljni su `cmake`, `build-essential` (g++ s C++20) i `git`. OpenMP (`libgomp`) dolazi uz GCC.

### 2. Solver (konzola)

```bash
cmake -S Solver -B Solver/build -DCMAKE_BUILD_TYPE=Release
cmake --build Solver/build --parallel
./Solver/build/smoke_tests
./Solver/build/smoke_cli --grid 64
```

### 3. Vizualizacija (Renderer + dim)

```bash
cmake -S Renderer -B Renderer/build -DCMAKE_BUILD_TYPE=Release
cmake --build Renderer/build --parallel
cd Renderer && ./run.sh
```

Kao i drugdje: poslije prve gradnje `-DFETCHCONTENT_FULLY_DISCONNECTED=ON`, a program se pokreće iz `Renderer/`.

---

## Poslije gradnje: šta pokrenuti

Na Windowsu programi imaju `.exe` i putanje se pišu s `\` (`Solver\build\smoke_cli.exe`).

| Šta | Komanda |
| :--- | :--- |
| Testovi tačnosti | `Solver/build/smoke_tests` ili `ctest --test-dir Solver/build --output-on-failure` |
| Simulacija u konzoli, vremena po fazi | `Solver/build/smoke_cli --grid 64 --steps 200` |
| Isto s OpenMP nitima | `Solver/build/smoke_cli --grid 64 --niti 8` |
| Demo za prezentaciju (M3 naspram M4) | `Solver/build/smoke_demo` (oko pola minute), `--puno` za 32³ do 128³ |
| Jedno jezgro, verzije jedna do druge | `Solver/build/smoke_lab --grid 64` |
| Benchmark u CSV | `Solver/build/smoke_bench --steps 100 --warmup 10 --output perf.csv` |
| Poređenje s referencom | `Solver/build/smoke_bench --verify Solver/reference/serial_64_100steps_pc2.bin` |
| Hardver i opcije gradnje | `Solver/build/smoke_bench --hwinfo` |
| Vizualizacija | iz `Renderer/`: `build/test-app/TestApp` |

Sve opcije programa: [`Solver/README.md`](Solver/README.md). Scene i upravljanje u vizualizaciji:
[`Integration/README.md`](Integration/README.md). Ukratko: prva scena je Terrain s jednom kutijom dima; dugme
**Smoke** u gornjoj traci otvara panel dima; tipke `1` do `9` biraju scenu (zadnje dvije su scena dima i
scena kuće); desni klik + miš rotira kameru, `X` skriva panel, `TAB` oslobađa miš.

## Česti problemi

| Problem | Rješenje |
| :--- | :--- |
| `cmake` ili `g++` nije prepoznat (Windows) | `C:\msys64\ucrt64\bin` nije u `PATH`-u; raditi iz MSYS2 UCRT64 terminala ili dodati u `PATH`. |
| `TestApp.exe` javi da nedostaje `libstdc++-6.dll`, `libgcc_s_seh-1.dll` ili `libwinpthread-1.dll` (Windows) | `TestApp.exe` nije statički povezan i traži MSYS2 DLL-ove. Pokrenuti ga preko `Renderer\run.bat` ili dodati `C:\msys64\ucrt64\bin` u `PATH`. |
| Komanda s `\` (npr. `Solver\build\smoke_tests.exe`) javi da program ne postoji (Windows) | Komanda je kucana u MSYS2 bash terminalu, koji briše `\`. Tamo pisati `/` (`./Solver/build/smoke_tests.exe`) ili raditi iz PowerShella ili `cmd`-a. |
| Konfiguracija Renderera pada na `stb` / git konfliktu | Dodati `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` (samo poslije prve uspješne konfiguracije). |
| Sve u prozoru je roze / magenta | Program nije pokrenut iz `Renderer/`, pa ne nalazi shadere. `cd Renderer` pa pokrenuti. |
| Windows blokira `smoke_tests.exe` ("Application Control policy") | Iste testove pokreće `Solver\build\smoke_cli.exe --selftest`. |
| Dim spor, u konfiguraciji `no OpenMP` | macOS: vidi [OpenMP na macOS-u](#2-solver-konzola-1). Windows/Linux: provjeriti da je kompajler GCC. |
| Bistro scena se ne pojavljuje | Njeni `.fbx` modeli nisu u repozitoriju: [`Renderer/docs/BistroAssetSetup.md`](Renderer/docs/BistroAssetSetup.md). Ostale scene rade. |
| Gradnja javlja čudne greške poslije promjene opcija | Obrisati build folder (`Solver/build` ili `Renderer/build`) i konfigurisati ponovo. |

## Status i dokumenti

Solver je implementiran, serijski optimiziran (M4: vektorizacija, AVX2 po fajlu uz provjeru procesora, fuzija
jezgara) i paraleliziran OpenMP nitima (odluke D19 i D26), bit po bit isti kao serijska verzija za svaki broj niti.
Serijski backend je i dalje zadani i referentni. Rezultati mjerenja (ubrzanje S, Δ, E) su u
[`docs/plan/PERF_LOG.md`](docs/plan/PERF_LOG.md); GPU nije dio ove, CPU faze (odluka D8), nego ide u idući dio projekta.

Urađeno poslije serijske faze (plan: [`docs/plan/EXECUTION_PLAN.md`](docs/plan/EXECUTION_PLAN.md)):

- **M4d, profil:** AMD uProf s hardverskim brojačima: [`docs/plan/PROFILE.md`](docs/plan/PROFILE.md),
  `perf/uprof/report_v2.html`.
- **D19/D20/D26, niti i rješavači pritiska:** wavefront Jacobi, topli start, red-black SOR, OpenMP
  (PERF_LOG.md, P-004, P-005, P-007; MATH.md, 5.1).
- **M-VIZ, vizualizacija:** dim u rendereru, više kutija dima po sceni (D21).
- **M-OBS, prepreke:** čvrsti i porozni predmeti iz `.obj` fajla, pokretne prepreke, prozori
  ([`docs/plan/OBSTACLES.md`](docs/plan/OBSTACLES.md)); bez prepreka rezultat je i dalje bit po bit isti.
- **D22 do D25, scena kuće:** namještaj, do 8 izvora i 8 ventilatora, prozori, gašenje izvora.
- **Izvještaj i prezentacija:** [`docs/plan/REPORT_DRAFT.md`](docs/plan/REPORT_DRAFT.md),
  [`docs/PREZENTACIJA.md`](docs/PREZENTACIJA.md).

Pregled svih dokumenata i redoslijed čitanja: [`docs/plan/README.md`](docs/plan/README.md). Stanje po stavkama:
[`docs/plan/PLAN.md`](docs/plan/PLAN.md). Pravila za rad s Claude CLI-jem: [`CLAUDE.md`](CLAUDE.md).
