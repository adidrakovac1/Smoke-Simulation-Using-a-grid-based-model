# CLAUDE.md: pravila za rad na ovom repozitoriju

Ovaj fajl Claude CLI čita automatski pri pokretanju u ovom folderu.

## Šta je ovo

Studentski projekat za predmet **Paralelni računarski sistemi** (ETF Sarajevo): 3D simulacija
dima na mreži ćelija (Eulerov pristup) u C++-u, koju kasnije paraleliziramo (OpenMP, SIMD,
eventualno GPU) i mjerimo ubrzanje. Dim prikazujemo u postojećem OpenGL rendereru.

**Serijski backend ostaje zadani u `SolverConfig{}` i referentni**, uključujući M4 optimizacije. Odluka D18
je uvela CPU backend sa `std::thread`; **odluka D19 (2026-11-17)** ga je pretvorila u najbržu verziju (tim niti
za cijeli korak, wavefront Jacobi, fuzija jezgara), bit po bit istu kao serijska za svaki broj niti. **D26
(2026-12-06):** niti su OpenMP (`#pragma omp parallel` / `barrier` / `single`, `libgomp`), `ThreadPool.h` je obrisan.
Vizualizacija (`Integration/`) koristi `CpuParallel`; ostali programi ga uključuju sa `--niti T`. GPU ostaje van
ove, CPU faze (D8); **D27 (2026-12-13):** GPU je idući dio projekta, u folderu `GPU/` (`GPU/README.md`), a `Solver/` je
CPU referenca; **D28 (2026-12-16):** GPU je OpenGL 4.3 compute, gradi se i pokreće odvojeno, i zbog njega se ništa u
`Solver/`, `Integration/` i `Renderer/` ne mijenja; **D29 (2026-12-23):** samo OpenGL, na macOS-u (4.1) iste formule
rade kroz fragment shadere (bez Metala i CUDA-e); **D30 (2026-12-23):** GPU ima multigrid za pritisak (samo `GPU/`, CPU ga nema); **D31 (2026-12-24):** scena
zgrade na dva sprata postoji samo u `GPU/`; **D32, D33 (2026-12-24):** na GPU-u SOR preskače zidove, dim ima boje po izvoru, a zgrada se
uređuje kao kuća; **D34 (2026-12-24):** GPU crta dim u pola rezolucije i svjetlo računa po ćeliji (samo crtanje); **D35 (2026-12-24):** zgrada ima vrata na svim sobama, zatvorena malo propuštaju (samo `GPU/`); `#pragma omp simd` je i dalje tehnika T8. **D20:** topli start pritiska,
red-black SOR i spavanje niti (`ThreadWait::Block`, niži CPI) su opcije koje mijenjaju rezultat ili brzinu;
zadani `SmokeParams{}` je i dalje referenca, a vizualizacija koristi red-black SOR (MATH.md 5.1). Ostale tehnike
koje mijenjaju rezultat (multigrid, FMA, ...) traže novu odluku tima.

**Plan rada od 2026-11-11: `docs/plan/EXECUTION_PLAN.md` je izvršen (2026-11-13):** M4d (profiling, uProf), M-VIZ
(vizualizacija), M-OBS (prepreke/mesh); tačke G0 do G3 su prošle. Šta još čeka Ermina ili tim piše u
`docs/plan/TODO/MOBS_HANDOFF.md`. Za novi rad prvo predloži plan. Najvažnije pravilo objašnjavanja ispod vrijedi
i dalje: Ermin uči.

## Sljedeći zadatak (Adi će uraditi; PC-1, Mac; planirano za 2026-12-25)

**Izmjeriti vrijeme GPU koraka po fazama.** Još nije urađeno. Pokreće se na Macu (PC-1), kad Adi kaže da je računar slobodan.

1. U `GPU/apps/gpu_compare` dodati ispis vremena po fazama; mjerač već postoji (`GPU/src/StageTimer.h`). CPU kod se ne mijenja.
2. Mjeriti zgradu (`--scena zgrada`) i 128³: 10 krugova poslije zagrijavanja, medijan/minimum/maksimum, put `fragment`. CPU za poređenje je
   gradnja sa svim nitima, `GPU/build-omp` (`libomp`, 10 niti), ne `GPU/build` (jedna nit).
3. Provjeriti da zbir faza približno odgovara cijelom koraku; samo mjerenje faza može usporiti korak.
4. Upisati kao GPU-006 u `PERF_LOG.md` i `perf/results.csv`, i dodati u PR #22.
5. **Ne ubrzavati ništa prije toga.** Najsporiju fazu i prijedlog reći korisniku, pa čekati odluku.

Polazna tačka (GPU-005): zgrada S = 1,73 prema 10 niti; stari broj 9,36 ne koristiti. PR #22 se **ne spaja na `main`** prije nego
izađe bodovanje prvog dijela projekta. Kad je zadatak gotov, obrisati ovaj odjeljak.

## Gdje je šta

- `Renderer/`: **tuđi kod** (OpenGL forward renderer prethodnog tima). Mijenja se samo prema odluci D13 i popisu u
  `docs/plan/ARCHITECTURE.md`, odjeljak 6; sve ostalo ne dirati.
- `Solver/`: **naš kod**, simulacija. Čisti C++20, **bez OpenGL-a, GLFW-a, GLM-a i bez ikakvog
  headera iz Renderera**.
  **Solver je implementiran i serijski optimiziran, s preprekama** (M0 do M4, M-OBS; eksperimentalni CPU backend je opt-in): javni interfejs u
  `Solver/include/smoke/`, faze u `Solver/src/stages/`. Gradi se i bez renderera:
  `cmake -S Solver -B Solver/build -G "MinGW Makefiles"`. Nadograđuj ga, ne prepravljaj strukturu bez razloga.
  Bez prepreka rezultat mora ostati bit po bit isti kao PC-2 referenca (`smoke_bench --verify`).
- `Integration/`: urađeno u M-VIZ (vizualizacija, `Integration/README.md`); jedino mjesto koje uključuje i Solver i Renderer.
  Dim je u "nevidljivoj kutiji" koja se kasnije postavlja u scenu (`docs/plan/ARCHITECTURE.md`, odjeljak 8).
- `docs/`: literatura (`CPU_literatura/`, `GPU_literatura/`) i naši dokumenti u `docs/plan/`.

**Prije bilo kakvog rada pročitaj:** `docs/plan/ARCHITECTURE.md`, `PLAN.md`, `MATH.md`,
`VERIFICATION.md`. Ako se nešto u kodu kosi s njima, zaustavi se i pitaj, nemoj tiho odstupati.

## Okruženje (Windows)

- Kompajler: MSYS2 MinGW-w64 (UCRT64), `g++`; `mingw32-make`; CMake 3.26+.
- Gradnja Solvera (primjer): `cmake -S Solver -B Solver/build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release`
  pa `cmake --build Solver/build --parallel`.
- Putanja projekta **ne smije imati razmake**.
- Referentna gradnja: bez `-ffast-math`, bez `-march=native`.

## Pravila koda

- C++20. Imena i komentari u kodu na **engleskom** (kao u Rendereru).
- Namespace `smoke`. Serijske faze u `smoke::serial`.
- Polja su `float`, poseban niz po veličini, `i` je najbrži indeks, ghost sloj od jedne ćelije.
- Nema globalnog stanja ni `static` pomoćnih nizova u funkcijama; nema slučajnih brojeva u koraku.
- Svaka faza koraka mjeri svoje vrijeme.
- Novu zavisnost (biblioteku) ne dodavati bez pitanja.
- Ne izmišljati brojeve (pragove, konstante) koje moramo izmjeriti ili pročitati u radu: ostaviti
  `TODO(measure)` ili `TODO(paper: <rad, jednadžba>)` i reći korisniku.
- Git: grane `feature/<naziv>`, `bugfix/<naziv>`, `docs/<naziv>`; poruke `tip(opseg): opis`.
  Commit na feature granama je dozvoljen na kraju svakog zadatka iz `EXECUTION_PLAN.md`; push, merge i rad na `main` samo kad korisnik traži.

## Optimizacija i mjerenje (obavezna pravila)

Detalji su u `docs/plan/OPTIMIZATION.md` i `docs/plan/PERF_LOG.md`. Ukratko:

- Redoslijed: **prvo nivo 1** (tehnike iz laba u `docs/reference/PRS_Vektorizacija/`: redoslijed petlji,
  `restrict`, auto-vektorizacija, `omp simd`, poravnanje, maske bez grananja, AVX2 s rezervnom putanjom,
  tiling), **tek poslije nivo 2, i to samo sekvencijalni dio** (fuzija jezgara, red-black, multigrid,
  FMA...; OPTIMIZATION.md, odjeljak 3.1). Ne prelazi na nivo 2 bez odobrenja i bez dokaza da je nivo 1
  iscrpljen. GPU (odjeljak 3.2) se ne piše u CPU dijelu (odluka D8), nego u folderu `GPU/` kao idući dio (D27); OpenMP niti su dozvoljene od D26.
- Optimizacija počinje tek u M4; u M1 do M3 piši jasan i ispravan kod, bez optimizacija.
- **Jedna izmjena po koraku.** Prvo tačnost (testovi i poređenje s referentnim rezultatom), pa mjerenje.
- Svaka izmjena radi brzine mora imati: hipotezu, **poređenje s osnovom u istoj sesiji na istom računaru**
  (Release, zagrijavanje, najmanje 10 ponavljanja, medijan/minimum/raspon), ubrzanje **S** i deltu **Δ**,
  i unos u `PERF_LOG.md` te `perf/results.csv` u istom commitu. Zapiši i izmjene koje **nisu** pomogle.
- Ne objavljuj apsolutna vremena kao zaključak. Zaključci su u S, Δ i E (efikasnost memorije), uz otisak računara.
- Ne izmišljaj brojeve. Ako nešto nije izmjereno, napiši "nije izmjereno".
- Gradnja je uvijek Release; AVX2 samo po fajlu uz provjeru procesora u toku rada; bez `-march=native` i bez
  `-ffast-math` u referentnoj verziji.

## Kako objašnjavati (važno)

Korisnik **uči**, nije mu dovoljan samo kod. Za svaki dio koji pišeš objasni:
1. **šta je to** (npr. šta je ghost sloj, šta radi `project`),
2. **odakle dolazi** (koji rad i koja jednadžba, ili koja odluka u dokumentima),
3. **kako se povezuje** s ostalim dijelovima (ko ga poziva, šta mu daje).

Objašnjenja u razgovoru piši na **bosanskom**, jasno i redom. Prije većih koraka kratko reci šta
ćeš uraditi i zašto. Poslije svakog koraka reci kako se provjerava da radi.

## Radni tok

1. Za svaki milestone iz `PLAN.md` prvo predloži plan (fajlovi, funkcije, testovi), sačekaj odobrenje.
   (`EXECUTION_PLAN.md`, odobren 2026-11-11, je izvršen; za rad poslije njega opet vrijedi ovo pravilo.)
2. Piši test zajedno s kodom. Milestone je gotov tek kad je njegov kriterij završetka ispunjen.
3. Poslije izmjene pokreni izgradnju i testove i prijavi tačan rezultat (i ako nešto nije prošlo).
4. Kad se donese odluka (D1 do D7 ili nova), upiši je u odgovarajući dokument.
