# Solver

Naša simulacija dima. **Samostalan projekat**: ne zavisi od Renderera, OpenGL-a, GLFW-a ni GLM-a, i (zasad)
ne skida nikakve biblioteke, pa se gradi i na računaru bez grafičke kartice i bez interneta.

Pravila i razlozi: [`../docs/plan/ARCHITECTURE.md`](../docs/plan/ARCHITECTURE.md).

## Gradnja i pokretanje

Windows (MSYS2 MinGW, vidi uputstvo u `../docs/`):
```
cmake -S Solver -B Solver/build -G "MinGW Makefiles"
cmake --build Solver/build --parallel
```
(Pokreće se iz korijena repozitorija. Gradnja je po zadanom **Release**.)

Linux / macOS: isto, bez `-G "MinGW Makefiles"`. Instalacija alata po sistemu, OpenMP na macOS-u (`libomp`) i
poznati padovi testova na macOS-u: [glavni README](../README.md#šta-se-gradi).

CMake pri konfiguraciji ispisuje šta je uključeno; to treba pogledati prije mjerenja:
- `smoke_solver: AVX2 kernels built (run-time check)` ili `no AVX2 kernels` (ARM, ili `-DSMOKE_ENABLE_AVX2=OFF`);
- `smoke_solver: OpenMP ... (threads)` ili `no OpenMP: CpuParallel runs on one thread`.

Opcije gradnje (`-D...=ON/OFF`): `SMOKE_BUILD_CLI/TESTS/BENCH/LAB/PROF` (koji programi se grade, zadano svi),
`SMOKE_DISABLE_VECTORIZATION` (osnova B0), `SMOKE_ENABLE_AVX2`, `SMOKE_PROFILE_BUILD` (simboli za profiler, u
zasebnom folderu `Solver/build-prof`), `SMOKE_ADVECTION_GATHER` (ručna AVX2 gather advekcija, zadano isključena).

| Program | Čemu služi |
| :--- | :--- |
| `smoke_cli` | konzolni program: pokreće simulaciju i ispisuje vrijeme po fazi (`../docs/plan/CLI_OUTPUT.md`) |
| `smoke_tests` | provjere tačnosti (`../docs/plan/VERIFICATION.md`) |
| `smoke_bench` | CSV benchmark, referentni rezultat i kalibracija računara |
| `smoke_prof` | ustaljeno opterećenje za profiler (AMD uProf): `--grid N --seconds S --stage all\|jacobi\|advect\|forces`; `--version m4\|m3auto\|m3` (samo uz `--stage all`) bira kod koji radi mjerene korake: finalni solver, M3 kod sa zadanim opcijama ili naivni M3 kod bez vektorizacije (isti fajlovi kao u `smoke_demo`); profilna gradnja je `-DSMOKE_PROFILE_BUILD=ON` u `Solver/build-prof` (`../docs/plan/PROFILE.md`, odjeljak 3) |
| `smoke_lab` | poređenje verzija jednog jezgra jednu do druge (M3 bez vektorizacije, ručno odmotavanje, AoS/SoA, auto, restrict, AVX2, fuzija), s vremenom, ubrzanjem i provjerom tačnosti, kao primjer iz laba; za demonstraciju |
| `smoke_demo` | **program za prezentaciju**: cijela simulacija u tri verzije (Neoptimizirana M3, M3 + auto-vektorizacija, Optimizirana M4), ukupno vrijeme, ms po koraku, koraka u sekundi, vrijeme po fazi, ubrzanje S i provjera tačnosti; zatim tablice `smoke_lab` i spisak izmijenjenih funkcija i tehnika |

`smoke_demo` bez argumenata (mreža 64³, 100 koraka, 3 runde) traje oko pola minute; `smoke_demo --puno` radi
mreže 32³ do 128³ (nekoliko minuta). Ostale opcije: `--grid N`, `--koraci K`, `--runde R`, `--niti T`, `--bez-jezgara`.
Verzija C je serijska po zadanim postavkama; `--niti T` uključuje paralelni backend `CpuParallel` (OpenMP niti,
odluke D19 i D26, bit po bit isti rezultat kao serijski). `smoke_cli` i `smoke_bench` također primaju `--niti T`;
bez opcije uvijek rade serijski backend.
Na Windowsu `smoke_demo --odvojeno` otvara tri zasebne konzole (A, B i C), pokreće ih redom radi poštenog
mjerenja, a svaki prozor ostaje otvoren do Enter. Na macOS-u ista opcija pokreće A, B i C redom i sprema
njihove ispise u `smoke_demo_A.txt`, `smoke_demo_B.txt` i `smoke_demo_C.txt` pored izvršne datoteke; postojeći
fajlovi se prepisuju. Može se kombinovati s `--grid N`, `--koraci K`, `--runde R`, `--niti T` i `--puno`; svaki ispis
sadrži napredak po rundi, vrijeme po fazi, ukupno vrijeme i FNV-1a hash gustine za poređenje rezultata.
Ispis se ne radi između koraka zagrijavanja i mjerenja. Ovaj demo služi za poređenje verzija; za rezultate
u `PERF_LOG.md` koristi se `smoke_bench`. Verzija A je namjerno bez vektorizacije i može trajati znatno duže
od B i C.

Primjer na Windowsu: `.\Solver\build\smoke_demo.exe --odvojeno --grid 32 --koraci 20 --runde 3`.
Primjer na macOS-u: `./Solver/build/smoke_demo --odvojeno --grid 32 --koraci 20 --runde 3`.
Neoptimizirana verzija je M3 kod (commit `73ceb9e`), kopiran u `demo/M3Solver.inc` i preveden dvaput
(`demo/m3_b0.cpp` bez vektorizacije, `demo/m3_b1.cpp` sa zadanim oznakama); Optimizirana verzija je
`smoke::SmokeSolver`. Računar za vrijeme mjerenja treba biti miran.

`smoke_lab` (npr. `Solver/build/smoke_lab --grid 64`, ili samo jedno jezgro sa `--kernel jacobi` /
`--kernel advekcija`) traje nekoliko sekundi i pokazuje ubrzanje **jednog jezgra** (Jacobi i advekcija). Ubrzanje cijelog koraka, mjereno po protokolu iz `../docs/plan/OPTIMIZATION.md` (odjeljak 4,
odluka D10), je u `../docs/plan/PERF_LOG.md`.

Primjeri: `smoke_cli --grid 128 --steps 200`, `smoke_cli --nx 64 --ny 128 --nz 64 --quiet`,
`smoke_cli --grid 64 --niti 8 --solver rbgs --omega 1.5 --warm` (postavke vizualizacije, odluka D20).
Sve opcije: `smoke_cli --help`.
Benchmark: `Solver/build/smoke_bench --steps 100 --warmup 10 --output perf.csv`;
kalibracija: `Solver/build/smoke_bench --calibrate`; hardver i opcije gradnje: `Solver/build/smoke_bench --hwinfo`;
konvergencija Jacobija (divergencija i ostatak za K = 10 do 1000): `Solver/build/smoke_bench --convergence`
(`../docs/plan/MATH.md`, odjeljak 5);
referenca: `Solver/build/smoke_bench --reference Solver/reference/serial_64_100steps_<racunar>.bin`;
poređenje s referencom: `Solver/build/smoke_bench --verify Solver/reference/serial_64_100steps_pc2.bin`
(referenca zavisi od računara i kompajlera, vidi `../docs/plan/VERIFICATION.md`, odjeljak 3).
B0 bez vektorizacije gradi se s `-DSMOKE_DISABLE_VECTORIZATION=ON`; zadani B1 koristi optimizacije
kompajlera.
Testovi: `ctest --test-dir Solver/build --output-on-failure` ili direktno `smoke_tests`. CTest prikazuje verzije
A, B i C iz `smoke_demo` kao tri zasebna testa: A se provjerava na ponovljivost i konacnu gustinu, a B i C se
bit-po-bit porede s A. Puni `smoke_tests` ih isključuje kako se ne bi izvršavali dvaput.
Ako Windows blokira `smoke_tests.exe` ("Application Control policy"), iste testove pokreće `smoke_cli --selftest`.

## Šta je u folderima

```
include/smoke/    javni headeri; SmokeSolver.h je jedina klasa koju drugi koriste
src/              implementacija; src/stages/ ima po jednu datoteku za svaku fazu koraka (+ *_avx2.cpp)
apps/smoke_cli/   konzolni program
apps/smoke_prof/  ustaljeno opterećenje za profiler
apps/common/      zajednički pomoćni headeri (PGM slike, scenariji prepreka)
tests/            testovi (doctest, odluka D5); pokretanje: smoke_tests ili smoke_cli --selftest
third_party/      doctest.h (zapakovan u repozitorij, bez preuzimanja pri gradnji)
bench/            smoke_bench (mjerenje, referenca, kalibracija)
lab/              smoke_lab: stare (M3) i demonstracijske verzije jezgara
demo/             smoke_demo: M3 kod (M3Solver.inc) preveden bez i s vektorizacijom
reference/        referentni rezultati serijske verzije po računaru (pc1, pc2)
```

## Stanje (2026-12-13)

Radi cijeli korak s opcionim vorticity confinementom, serijski optimiziran u M4 (vektorizacija, AVX2 po fajlu,
fuzija jezgara u advekciji); rezultat je bit po bit isti kao referenca snimljena prije optimizacije.
Paralelni backend `CpuParallel` (D19, od D26 OpenMP: jedna paralelna regija po koraku, wavefront Jacobi) je bit po
bit isti kao serijski za svaki broj niti; serijski je i dalje zadani u `SolverConfig{}`. Opcije koje mijenjaju
rezultat ili brzinu (D20): topli start pritiska, red-black SOR, spavanje niti (`ThreadWait::Block`).
Prepreke (`SmokeSolver::setObstacles`, `ObstacleGrid`, `voxelize`, `loadObj`), pokretne prepreke i ćelije za
izlaz (D23) te gašenje dima (D25, zadano isključeno) su opisani u `../docs/plan/OBSTACLES.md`.
Do 8 izvora i 8 ventilatora (D22, `../docs/plan/MATH.md`, odjeljak 3).

`smoke_tests` ima 87 test slučajeva: T1 do T10, prepreke, D23, D25, raspon slojeva (`SlabRange`), paralelni
backend i zasebne provjere verzija A/B/C iz demonstracije. Na macOS-u bez OpenMP-a dva padaju (objašnjenje u
[glavnom README-u](../README.md#macos)).
Mjerenje s preprekom: `smoke_bench --obstacle sphere|blanket`; opterećenje za profiler: `smoke_prof`.
Zadani confinement `ε = 5` vizualno je podešen na 64³; `smoke_cli --vorticity-eps 0` ga isključuje.
