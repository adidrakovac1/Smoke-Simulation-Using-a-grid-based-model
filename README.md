# Smoke-Simulation-Using-a-grid-based-model

3D simulacija dima na mreži ćelija (Eulerov pristup) u C++-u, projekat za predmet
**Paralelni računarski sistemi** (ETF Sarajevo). Cilj: serijska verzija, pa ubrzanje (vektorizacija,
OpenMP, eventualno GPU) uz mjerenje šta je koja tehnika donijela, i na kraju prikaz dima u OpenGL rendereru.

**Tim:** Ermin Hadžić, Ajdin Đinalić, Adi Drakovac.

## Struktura

| Folder | Šta je |
| :--- | :--- |
| `Solver/` | **Naš kod**: simulacija dima. Samostalan CMake projekat, bez OpenGL-a, gradi se i pokreće bez renderera. |
| `Renderer/` | OpenGL forward renderer prethodnog tima (tuđi kod, ne diramo ga osim navedenih mjesta). |
| `Integration/` | Spoj Solvera i Renderera: dim u rendereru (ray marching) i prepreke iz `.obj` fajla. |
| `docs/` | Literatura (PDF), uputstvo za Windows i planovi u `docs/plan/`. |
| `perf/` | Evidencija mjerenja (`results.csv`). |

Programi u `Solver/build`: `smoke_cli` (simulacija u konzoli), `smoke_tests` (62 testa), `smoke_bench`
(mjerenje, `--verify`, `--calibrate`, `--hwinfo`), `smoke_lab` i `smoke_demo` (poređenje verzija); opis je u
[`Solver/README.md`](Solver/README.md).

Početi čitanjem: [`docs/plan/README.md`](docs/plan/README.md).

## Brzi početak (Windows, MinGW)

Instalacija alata i pokretanje renderera: [`docs/Windows_Setup_Uputstvo.pdf`](docs/Windows_Setup_Uputstvo.pdf).

Solver (ne treba renderer ni internet):

```
cmake -S Solver -B Solver/build -G "MinGW Makefiles"
cmake --build Solver/build --parallel
Solver\build\smoke_tests.exe
Solver\build\smoke_cli.exe --grid 64
```

## Brzi početak (macOS)

Solver: iste komande bez `-G "MinGW Makefiles"`, programi su `./Solver/build/smoke_tests` itd.
Vizualizacija (Renderer s dimom):

```
cmake -S Renderer -B Renderer/build -DCMAKE_BUILD_TYPE=Release
cmake --build Renderer/build --parallel
cd Renderer && ./run.sh
```

Renderer na macOS-u (OpenGL 4.1, Retina) ima nekoliko izmjena koje važe samo za macOS (`#ifdef __APPLE__`); Windows
verzija je ista. Detalji i ograničenja: [`Integration/README.md`](Integration/README.md#macos).

## Status

Solver je implementiran i serijski optimiziran (M0 do M4; PC-2: cijeli korak 2.2x do 3.2x brži od osnove bez
vektorizacije B0, bit po bit isti rezultat; [`docs/plan/PERF_LOG.md`](docs/plan/PERF_LOG.md), odjeljak 7).
Poslije toga je urađeno (plan: [`docs/plan/EXECUTION_PLAN.md`](docs/plan/EXECUTION_PLAN.md)):

- **M4d, profil:** AMD uProf s hardverskim brojačima, tabela hardvera i nalazi u
  [`docs/plan/PROFILE.md`](docs/plan/PROFILE.md); HTML izvještaji `perf/uprof/report_v1.html` (serijske verzije,
  do 2026-11-15) i `perf/uprof/report_v2.html` (sve sesije, i verzije s nitima D19/D20).
- **D19/D20, niti i rješavači pritiska:** tim niti, wavefront Jacobi, topli start, red-black SOR
  ([`docs/plan/PERF_LOG.md`](docs/plan/PERF_LOG.md), P-004 i P-005; MATH.md, 5.1).
- **M-VIZ, vizualizacija:** dim u rendereru ([`Integration/README.md`](Integration/README.md)).
- **M-OBS, prepreke:** čvrsti i porozni predmeti iz `.obj` fajla
  ([`docs/plan/OBSTACLES.md`](docs/plan/OBSTACLES.md)); bez prepreka rezultat je i dalje bit po bit isti.
- **Nacrt izvještaja:** [`docs/plan/REPORT_DRAFT.md`](docs/plan/REPORT_DRAFT.md).

Stanje po stavkama je u [`docs/plan/PLAN.md`](docs/plan/PLAN.md). Paralelizacija na CPU-u radi
preko OpenMP niti (odluka D26); GPU nije u planu (odluka D8).
