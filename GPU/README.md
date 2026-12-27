# GPU implementacija (idući dio projekta)

Ovaj folder sadrži **GPU implementaciju** iste simulacije dima (odluke D27 do D31,
[`docs/plan/PLAN.md`](../docs/plan/PLAN.md)). Tehnologija je **OpenGL**:
compute shaderi na Windowsu i Linuxu (4.3+), fragment shaderi na macOS-u (4.1), s istim formulama (odjeljak 3).

> **Status (2026-12-23):** sve faze simulacije rade na GPU-u (G2), poređenje s CPU-om postoji (G3, mjerenja nisu
> završena), a scena kuće i scena dima iz CPU dijela rade s GPU dimom (G4). Pritisak se može
> rješavati i multigridom (D30, odjeljak 6). Provjereno na Macu, a na Windowsu je Ermin 2026-12-24 potvrdio oba puta (pregled PR-a #22).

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
| PC-2 (Ryzen 5 5500, Windows) | RTX 4060 Ti (drajver 610.88) | 4.6 | kod 0, putevi `compute` i `fragment` (Ermin, 2026-12-24, kod `e4c497e`) |

### Scena kuće s GPU dimom (`smoke_gpu_viz`)

Zaseban build folder, jer se gradi i Renderer (prvi put preuzima njegove biblioteke):

```
cmake -S GPU -B GPU/build-viz -DCMAKE_BUILD_TYPE=Release -DSMOKE_GPU_BUILD_VIZ=ON
cmake --build GPU/build-viz --parallel
./GPU/build-viz/smoke_gpu_viz
```

Na Windowsu se dodaje `-G "MinGW Makefiles"`, a program je `GPU\build-viz\smoke_gpu_viz.exe`. Tipka `1` je kuća, `2`
scena dima, `3` zgrada (odjeljak 7); upravljanje je isto kao u CPU verziji. **Dugme `Smoke` u gornjem meniju** otvara panel
scene i s njim GPU prozore (pritisak, a za kuću i kutiju i boje). Scene su fajlovi iz `Integration/`, nepromijenjeni: kompajliraju se
uz `viz/include/smoke/SmokeSolver.h`, klasu istog imena koja posao šalje u `GpuSolver`. Zato u logu scene i dalje piše
`CpuParallel, 0 threads`; red `this solver runs on the GPU` kaže šta stvarno radi. Gustina se crta direktno iz teksture
na GPU-u. Izuzetak je panel prozora kuće (D25), koji računa srednju gustinu na CPU-u, pa scena kuće svaki korak
kopira gustinu na CPU samo za te brojeve.

### Poređenje s CPU-om (`smoke_gpu_compare`)

`./GPU/build/smoke_gpu_compare [--koraci N] [--mreza N] [--put compute|fragment] [--sor cpu|gpu] [--faze ne|cekanje|upiti] [--pakovano da|ne] [--samo cpu|gpu] [--kopija ne|da] [--prepreke dio|cijele] [--spojeno da|ne]` pokreće četiri scenarija
na oba i ispisuje razliku i vrijeme koraka. Prvi rezultat (PC-1, Apple M4, put `fragment`, 64³, 100 koraka): relativna L1 razlika
gustine je između 2,1e-6 i 2,9e-5. Razlika raste s brojem koraka, jer je strujanje haotično: na mreži kuće
(192x40x152) se poslije 200 koraka i CPU s izvorom promijenjenim za 1e-6 razlikuje od običnog CPU-a isto koliko i GPU
(L1 oko 0,45). SOR ovdje radi po CPU pravilu (`--sor cpu`, zadano), jer GPU inače preskače ćelije zida (D32). Zato se tolerancija mora zadati za mali broj koraka, a ne za dug rad scene.

- **Granica (Erminov prijedlog, PR #22):** relativna L1 razlika na 10. koraku smije biti najviše 1e-5, inače program završi s kodom 1. Izmjereno je tu
  najviše 1,5e-6 (PC-1) i 1,3e-6 (PC-2), oba puta u zgradi. Kasniji koraci se samo ispisuju. Ne provjerava se s `--sor gpu` kad ima prepreka.
- **Pogrešna opcija ili vrijednost** (npr. `--put fragmnt`) je greška, kod 1.
- **S je samo za korak.** Kad se prepreke pomjeraju, ispisuje se i prosječno vrijeme `setObstacles` i S s njim, a sa `--kopija da` i kopija gustine na CPU i S s njom.
- **`setObstacles` radi samo oko promjene (D38, GPU-011).** CPU nađe kvadar oko ćelija koje su se promijenile ili se kreću, uz rub od dvije ćelije. Samo se on šalje na GPU i samo u njemu rade shaderi; van
  njega je zadnji korak već ostavio iste vrijednosti. Rezultat je isti bit po bit. U zgradi s vratima u pokretu na PC-1: 8,50 → 2,35 ms, pa je S koraka s preprekama 2,05 → 2,73 (S samog koraka 2,39 u
  istoj sesiji). CPU verzija i dalje radi na cijeloj mreži i to se mora navesti uz taj S. `--prepreke cijele` vraća stari način.
- **Gradijent i zidovi u jednom prolazu (D40, GPU-013).** Ćelija zida sama računa novu brzinu svojih otvorenih susjeda (`gradient_solids.glsl`), pa otpada poseban prolaz kroz cijelu mrežu. Isti rezultat bit po bit na PC-1; korak zgrade 16,25 → 15,27 ms.
  Pravilo za zidove je u `solid_rule.glsl` i dijele ga oba načina. `--spojeno ne` vraća stari način.
- **Sile i zidovi u jednom prolazu (D41, GPU-016).** Isto za pojačanje vrtloga (`confinement_solids.glsl`); korak zgrade na PC-2 4,37 → 3,98 ms. Isti rezultat bit po bit; `--spojeno ne` vraća i ovo.
- **Advekcija brzine i zidovi u jednom prolazu (D42, GPU-017).** Isto (`advect_velocity_solids.glsl`); 3,99 → 3,62 ms, pa je u zgradi na PC-2 S samog koraka **19,1**, a s preprekama **11,3**.
  Na PC-1 (GPU-019) D41 i D42 skrate korak zgrade 15,59 → 14,68 → 13,74 ms, pa je S **2,64**, a s preprekama **2,89**. D42 se tamo razlikuje na nivou zaokruživanja (najviše 6,7e-6), a D41 ne.

**S prema CPU-u sa svim nitima** (PC-1, Apple M4, 10 niti, put `fragment`; PERF_LOG.md, GPU-007; 32³ je mjeren samo prije D36, S = 0,30 do 0,69):

| Mreža | Ćelija | S, Jacobi | S, SOR | S, prepreke i ventilator |
| :--- | ---: | ---: | ---: | ---: |
| 64³ | 0,26 mil. | 1,04 | 0,82 | 0,76 |
| 96³ | 0,88 mil. | 1,88 | 1,82 | 1,74 |
| 128³ | 2,10 mil. | 1,69 | 2,15 | 1,99 |
| 192³ | 7,08 mil. | 1,16 | 2,32 | 2,04 |
| zgrada | 2,95 mil. | – | – | **2,25** |

**Za S se CPU i GPU mjere odvojeno** (`--samo gpu`, pa `--samo cpu`): kad se smjenjuju, na M4 usporavaju jedno drugo (GPU-007).

**PC-2** (Ryzen 5 5500, 6 niti; RTX 4060 Ti, put `compute`; izmjerio Ermin, medijan 10 krugova, samo korak; kod `e4c497e`, brojevi su iz pregleda PR-a #22; noviji za zgradu su ispod tabele, GPU-015):

| Mreža | S, Jacobi | S, SOR | S, prepreke i ventilator |
| :--- | ---: | ---: | ---: |
| 64³ | 16,1 | 5,9 | 7,6 |
| 96³ | 12,8 | 13,0 | 13,7 |
| 128³ | 9,3 | 11,9 | 11,2 |
| 192³ | 8,6 | 14,4 | 11,9 |
| zgrada | – | – | **14,6** (70,2 / 4,81 ms) |

Poslije D38 i D40 (GPU-015, kod `13d89dc`): korak zgrade je 4,37 ms i S = **15,5**; `setObstacles` je 13,93 → 4,87 ms, pa je S koraka s preprekama 5,1 → **10,1** (CPU i dalje radi na cijeloj mreži). Kopija gustine traje oko 10 ms, duže od samog koraka.
Najsporija faza su tamo sile (1,49 ms), pa divergencija + gradijent (1,26) i pritisak (1,21).

**Vrijeme po fazama prije D36** (`--faze cekanje`, 10 krugova; PERF_LOG.md, GPU-006). Poslije D36 je pritisak 5,33 ms, ostalo je približno isto (GPU-007):

| Faza (zgrada, put `fragment`) | ms | Udio u zbiru |
| :--- | ---: | ---: |
| pritisak | 9,86 | 39 % |
| sile | 4,86 | 19 % |
| divergencija + gradijent | 4,09 | 16 % |
| advekcija brzine | 2,83 | 11 % |
| advekcija dima i toplote | 2,34 | 9 % |
| izvori | 1,62 | 6 % |

Zbir (25,47 ms) je veći od običnog koraka (21,02 ms) jer program čeka GPU poslije svake faze, pa su udjeli približni.
`GL_TIME_ELAPSED` upiti (`--faze upiti`, i prozor vizualizacije) na M4 daju zbir od oko 220 % koraka, pa se na Macu ne koriste za zaključke.

GPU se na ovom računaru isplati od 96³. Da CPU na Macu koristi niti, treba `libomp`: iste tri `-DOpenMP_...` opcije iz glavnog `README.md` dodaju se uz `cmake -S GPU`.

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
| **G0** | `smoke_gpu_check`: OpenGL kontekst bez prozora, probni shader na svakom dostupnom putu, poređenje s CPU-om | kod 0 na Macu i na Windowsu | urađeno, oba puta (Windows: Ermin, 2026-12-24) |
| **G1** | kostur `GpuSolver`: polja kao 3D teksture (D29), `reset`, `resize`, `density()` | gustina je nula poslije `reset` | urađeno; provjera je dio `smoke_gpu_check` |
| **G2** | sve faze kao `GridKernel` formule, redoslijedom iz MATH.md, odjeljak 2, s preprekama; vrijeme svake faze preko `GL_TIME_ELAPSED` u `StepTimings` | rezultat blizu CPU reference (G3) | urađeno (provjerena oba puta) |
| **G3** | `smoke_gpu_compare`: isti scenarij na CPU-u i GPU-u, razlika i ubrzanje S po pravilima iz OPTIMIZATION.md | tolerancija dogovorena i izmjerena, unosi u PERF_LOG.md i `perf/results.csv` | program radi i provjerava toleranciju; mjerenja s PC-2 su upisana za zgradu (GPU-015) |
| **G4** | vizualizacija GPU verzije kao zaseban program (`GPU/viz`) sa scenama iz `Integration/` | kuća s GPU dimom radi, CPU vizualizacija nepromijenjena | urađeno na Macu; na Windowsu se sve tri scene crtaju, a miš i vrata nisu provjereni |
| **G5** | složenija GPU verzija, da se pokaže brzina GPU-a (odjeljak 5) | svaka izmjena posebno izmjerena | multigrid urađen (D30, odjeljak 6), zgrada na dva sprata (D31, odjeljak 7) |

Napomene:

- **G3.** CPU referenca se linka iz `Solver/` preko `add_subdirectory` u build folder GPU-a, s isključenim
  CPU programima i testovima. Fajlovi u `Solver/` ostaju isti. Mjeri se ubrzanje samog koraka, a sa
  `--kopija da` i s kopijom gustine GPU → CPU. Prozor tu kopiju ne pravi (crta iz teksture), osim za brojeve panela kuće.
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
  tačniju projekciju (**urađeno**, D30, odjeljak 6), konjugirani gradijent (za sada nije potreban, odjeljak 7), MacCormack ili BFECC advekcija, više izvora dima ili više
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
| 1. ostatak | koliko jednačina još nije zadovoljena: r = div − laplasijan(p) | `mg_residual` |
| 2. restrikcija | 8 finih ćelija postaje jedna gruba; desna strana je srednji ostatak puta 4, jer je h duplo veće | `mg_restrict` |
| 3. grubi nivo | isto to, rekurzivno, dok nijedna osa nema više od 4 ćelije | `mg_smooth`, `mg_balance` |
| 4. korekcija | rješenje grubog nivoa se interpolira i doda na p | `mg_correct` |
| 5. zaglađivanje | red-black iteracije uklone kratke greške nastale interpolacijom | `mg_smooth` |

**Prepreke.** Svi nivoi koriste istu jednačinu: kroz zatvorenu stranu ćelije nema protoka. Jacobi i SOR umjesto toga u
ćeliju zida upisuju srednji pritisak njenih otvorenih susjeda (`extend_into_solids`). Kod zida od bar dvije ćelije to je
isto osim na ivicama, a kroz prepreku od jedne ćelije taj pritisak curi na drugu stranu.

**Zidovi na grubim nivoima.** Gruba ćelija može biti pola zid, pola zrak. [Glimberg09] je tada cijelu proglasi zidom.
Mi za svaku stranu ćelije čuvamo koliki je dio otvoren, od 0 do 1 (`mg_faces`, `mg_coarsen_faces`): zid ostaje
zatvoren na svakom nivou, a vrata i prozori ostaju djelimično otvoreni. Ta razlika je naš izbor, nije iz rada.

**Greška koju je otkrila zgrada (D31).** Prva verzija je na najfinijem nivou imala staro pravilo za prepreke, a na grubim
novo. Kroz ploču stola (jedna ćelija) su se nivoi razilazili, ispravka je preskakala cilj i brzina je eksplodirala
poslije desetak koraka. Zato sada svi nivoi imaju istu jednačinu.

**Postavke** (`include/smokegpu/PressureSettings.h`) su izabrane mjerenjem na 64³, 128³ i kući: 2 ciklusa, V(0,2),
omega 1,15, 4 iteracije na najgrubljem nivou.

**Rezultat** (PC-1, put `fragment`, isti ulaz, start od p = 0; greška je rms ostatka prema početnom; detalji i ograde
u [PERF_LOG.md](../docs/plan/PERF_LOG.md), odjeljak 11):

| Mreža | SOR 1,5, 6 iteracija | Jacobi, 40 | Jacobi, 320 | multigrid, 1 ciklus | multigrid, 2 ciklusa |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 64³ | 25%, 2,9 ms | 7,5%, 6,5 ms | 2,2%, 50,5 ms | 9,3%, 6,0 ms | 0,69%, 10,9 ms |
| 128³ | 68%, 8,3 ms | 21%, 25,9 ms | 9,8%, 239,3 ms | 10%, 12,3 ms | 1,3%, 22,6 ms |
| 192³ | 100%, 33,2 ms | 31%, 83,5 ms | 19%, 759,0 ms | 12%, 28,4 ms | 1,9%, 63,5 ms |
| kuća 192x40x152 | 29%, 6,5 ms | 9,3%, 28,4 ms | 2,1%, 252,5 ms | 14%, 12,1 ms | 1,5%, 18,0 ms |
| zgrada 240x64x192 | 16%, 14,8 ms | 12%, 125,1 ms | 12%, 1048,9 ms | 18%, 18,0 ms | 1,9%, 30,4 ms |

- Bez prepreka u prva četiri ciklusa greška po ciklusu padne oko 6 do 13 puta, približno jednako na 64³, 128³ i 192³. To je
  glavno svojstvo multigrida.
- U kući i zgradi prva dva ciklusa rade dobro, a poslije trećeg greška pada sporo. Uzrok nije ispitan.
- **Kuća:** s multigridom nije brža, a razliku u dimu nismo vidjeli. Tu ostaje SOR.
- **Zgrada:** razlika je velika, ali zbog zidova, a ne broja iteracija (odjeljak 7).

**Pokretanje.** `smoke_gpu_pressure [--scena kutija|kuca|zgrada] [--mreza N] [--ponavljanja N]` ispisuje grešku i vrijeme
za sve metode. U `smoke_gpu_viz` se metoda bira u prozoru "GPU postavke", posebno za svaku scenu: kuća i
kutija kreću sa SOR-om, zgrada s multigridom i jednim ciklusom. U `GpuSolver` je zadana metoda iz `SmokeParams`, da
poređenje s CPU-om ostane isto. CPU nema multigrid, pa se on provjerava preko ostatka (`smoke_gpu_check`).

### Red-black SOR u pakovanim teksturama (D36)

**Šta je to.** Isti red-black SOR (MATH.md 5.1), drugačije spremljen. Crvene i crne ćelije imaju svaka svoju teksturu, a jedan RGBA teksel drži četiri ćelije iste boje, jednu iznad druge po z
(`shaders/sor_layout.glsl`). Prolaz zato radi samo na ćelijama koje mijenja, a za četiri ćelije čita susjede odjednom.

**Koraci:** `sor_pack` (pritisak i divergencija u pakovani oblik), 6 × `sor_sweep` za crvene i crne, `sor_unpack` (nazad u punu teksturu, koju čita gradijent). `sor_walls` jednom po promjeni prepreka zapiše koje
su ćelije zid i gdje im je zrak.

**Zašto nema posebnog prolaza za zidove:** ćelija zida uzima prosjek zraka oko sebe, a to su uvijek ćelije druge boje. Crna to računa u svom prolazu, a crvena na početku idućeg crvenog. Rezultat je isti do na zaokruživanje.

**Učinak** (PC-1, GPU-007): pritisak u zgradi 9,86 → 5,33 ms, cijeli korak 20,77 → 16,12 ms. Na 64³ bez prepreka je sporije. Isključuje se sa `PressureSettings::packedSor = false` ili `--pakovano ne`. Zgrada u
`smoke_gpu_viz` kreće s multigridom, pa tu dobitak važi tek kad se u `GPU postavke` izabere SOR.

## 7. Zgrada na dva sprata (D31)

Scena samo za GPU verziju: požar u kuhinji u prizemlju. `smoke_gpu_viz` kreće s njom (tipka `3`).

- **Prostor:** na svakom spratu hodnik, tri sobe na jugu i dvije na sjeveru, između njih stepenište. Dim na sprat može
  samo kroz otvor iznad stepenica.
- **Mreža:** 240x64x192 (2,95 miliona ćelija, 0,1 m), 2,5 puta više od kuće. U panelu postoji i 360x96x288 (nije mjereno).
- **Šta se mijenja u toku rada:** sve iz panela kuće i još vrata, prozori po spratu i boje (odjeljak 8).
- **Kod:** `scenes/Building.h` je jedan opis u metrima, bez OpenGL-a. Iz njega nastaju i slika (`viz/src/BuildingScene.cpp`)
  i prepreke, pa ista scena radi i na CPU-u: `smoke_gpu_compare --scena zgrada`.
- Vrata su do plafona, kao u kući (D23). S nadvratnikom na 2,2 m dim nije izašao iz sobe.

**GPU prema CPU-u** (PC-1, 10 krugova, GPU-007): medijan koraka 36,25 ms na CPU-u s 10 niti i 16,12 ms na GPU-u, **S = 2,25**. Prema jednoj niti je 8,81.
Raniji broj 9,36 (jedno pokretanje) se nije ponovio.

**SOR uz zidove gubi dim.** Ukupna količina dima (zbir gustine) poslije 300 koraka, ista scena:

| Metoda | Dim |
| :--- | ---: |
| SOR, 6 iteracija | 27 130 |
| SOR, 48 iteracija | 27 086 |
| Jacobi, 80 iteracija | 102 402 |
| multigrid, 1 ciklus | 107 945 |
| multigrid, 6 ciklusa | 107 380 |
| SOR, 6 iteracija, preskače ćelije zida (sada na GPU-u) | 96 522 |

Više iteracija ne pomaže. Red-black prolaz računa i ćelije unutar zida, pa crne ćelije uz zid čitaju pogrešan pritisak. Kad
se te ćelije preskoče, gubitak skoro nestane. Tako GPU sada radi (D32, `PressureSettings::sorSkipsSolids`; mjerenje: PERF_LOG.md,
GPU-003). **CPU verzija ima istu grešku**: poslije 100 koraka 16 439 sa SOR-om i 32 376 s Jacobijem. CPU kod nije mijenjan.

S jednim, dva i šest ciklusa dim se širi skoro isto (900. korak, na spratu: 7 233, 6 419, 6 131; sa SOR-om 0). Zato zgrada koristi jedan
ciklus. Slika tada traje oko 62 ms, a sa SOR-om oko 64 ms (po jedno pokretanje).

**Konjugirani gradijent (MGPCG) za ovu scenu nije potreban:** popravio bi grešku poslije trećeg ciklusa, a dim se već između prvog i
šestog jedva mijenja.

Brojevi u ovom odjeljku su iz scene opisane u `scenes/` (namještaj od kvadara, ventilatori u hodniku), koju koriste i mjerni
programi. U `smoke_gpu_viz` je od D33 namještaj iz kuće, a prvi ventilator stoji u kuhinji.

## 8. Uređivanje scene, boje i izvori (D32, D33)

**Šta je to.** U zgradi su namještaj, izvori i ventilatori sada predmeti koje korisnik dodaje, pomjera i briše, kao u kući
(D22 do D25). `HouseScene` poznaje samo svoju kuću i dio je CPU verzije, pa je taj kod prilagođen u `viz/src/BuildingObjects.cpp`
i `BuildingSceneUI.cpp`; klase `SceneObject`, `MousePicker` i dijelovi panela se koriste nepromijenjeni.

| Radnja | Kako |
| :--- | :--- |
| Otvori panel | dugme `Smoke` u gornjem meniju |
| Odaberi i pomjeri | lijevi klik i vuci; kroz namještaj koji se vuče dim ne prolazi, nego ga gura (D23) |
| Okreni, ukloni, odustani | `R`, `Delete`, `Esc` |
| `Brzina vremena` (0,1x do 3x, zadano 1x = stvarno vrijeme): zajednička za izvore, zrak i ventilatore | tab `Izvori` |
| Dodaj izvor (do 8), ventilator (do 8), namještaj, vlastiti `.obj` | tabovi `Izvori`, `Ventilatori`, `Namjestaj`; novo ide ispred kamere |
| Prebaci na drugi sprat | odaberi predmet, pa `Sprat` na dnu panela |
| Pogledaj prostoriju | dugme u dijelu `Prostorije` (svaka soba, hodnik i stepenište na oba sprata), ili `Page Up` / `Page Down` (na Macu `fn` + strelice) |
| Snimi sliku | `F12` |

Tok podataka: predmeti (metri) -> `SyncSolverParams` prije svakog koraka -> `SmokeParams` (dijelovi kutije, ćelije u sekundi)
-> uniforme shadera. Prepreke su samo namještaj i ventilatori s punim kućištem; pomjeranje izvora ih ne računa ponovo.

**Ventilator pokreće zrak, a dim samo ako ga mlaz dohvati.** Prvi ventilator je stajao u hodniku i duvao na visini 1,1 m, a dim je
pod plafonom. Dim u hodniku (zbir gustine, po jedno pokretanje):

| Prvi ventilator | 200. korak | 400. korak | Na spratu, 400. korak |
| :--- | ---: | ---: | ---: |
| ugašen (i drugi) | 593 | 19 007 | 0 |
| u hodniku, vodoravno | 415 | 17 097 | 0 |
| u hodniku, nagnut 20° gore | 337 | 18 033 | 0 |
| u kuhinji iza vatre, prema vratima (sada zadano mjesto) | 4 737 | 23 880 | 275 |

**Zadano u prozoru (D37, 2026-12-24).** Izvori griju 10/s kao u CPU kući (u `scenes/Building.cpp`, za mjerne programe, ostaje do 40/s);
poluprečnik i gustina su isti kao tamo. Ventilator: 6 m/s, poluprečnik 0,5 m, širenje 0,05, odziv 8/s, nagib 35° (prvi 10°). Razlog: uz 40/s uzgon nadjača mlaz od
3 m/s, na CPU-u isto kao na GPU-u. Pomak težišta dima niz mlaz poslije 60 koraka (kuhinja, ventilator 1,3 m od vatre, po jedno pokretanje, 40/s):
0,50 m na CPU-u i 0,52 m na GPU-u s mlazom od 3 m/s, 2,39 m s novim (bez nagiba). Tabela iznad je sa starim vrijednostima.

**Zašto ventilator dalje od vatre izgleda slabiji (GPU-009).** Zrak u mlazu je svuda skoro jednako brz, i dok se ventilator vuče (3,7 do 3,9 m/s kad stoji, oko 3,1 kad se
vuče 2 m/s). Ali dim je dalje od vatre samo pod plafonom, a mlaz s nagibom 15° prolazi ispod njega. S 35° pomjeri oko trećinu više dima, pa je to sada zadano za nove
ventilatore, a dugme `Nagni u dim` isto uradi postojećem. Prvi ventilator ostaje na 10°, jer gura dim kroz vrata kuhinje: s 35° ga u hodnik stigne upola manje. Gdje dima nema, ili je svuda
jednako gust, ni jak mlaz se ne vidi.

**Širok mlaz (D38, `smokegpu/FanJet.h`, samo prozor zgrade).** CPU pravilo gleda zaklon od odgovarajuće tačke lica ventilatora; uz zid je ona kod velikog radijusa u samom zidu, pa dio mlaza ne duva. Ovdje se gleda
od sredine. Uz to klizač `Jaci rub` (tab `Ventilatori`, `rimBoost`, 0 do 3, za sve ventilatore) brže ubrzava zrak na rubu, koji je inače dosta sporiji. Sa 3 se pomjeri 12 do 26 % više dima,
ali on više i kruži: u kuhinji sa zadanim ventilatorom zrak je od 1 do 2 m visine 1,39 umjesto 0,95 m/s. Zato je zadano 0 (GPU-009).

**`Provjetri sobu`** (tab `Zgrada`) uzima sobu koju gledaš, a inače onu s prvim izvorom: otvori njena vrata i prozore na tom spratu, i postavi prvi ventilator u hodnik da kroz vrata gura čist zrak. Vatru ne gasi. Ventilator u
sobi dim samo miješa. S upaljenom vatrom je 20 s poslije klika u kuhinji 40 % manje dima nego bez klika (GPU-014).

**Kućište gura dim.** Ventilator je u zgradi sada i prepreka (`Kuciste je prepreka`, zadano uključeno), pa se vuče kao namještaj: najviše 2 m/s simuliranog vremena, i dim ne prolazi
kroz njega. Visok je 1,3 m, pa kućište ne dira dim pod plafonom; njega pomjera mlaz.

**Vrijeme (D37, D39).** Simulacija radi 30 koraka u sekundi sa stalnim `dt` = 1/30 s, bez obzira na FPS. Vrijeme između slika se skuplja i troši u cijelim koracima, najviše dva po slici: ako računar ne stiže, dim uspori.
Zato iznad 30 FPS neke slike nemaju novi korak (na 60 FPS svaka druga). Za `Brzina vremena` ispod 1x koraka je i dalje 30 u sekundi, ali su kraći. Snimci (`SMOKE_SCENE_SHOT_FILE`) zadržavaju `dt` = 1/15 s, osim uz `SMOKE_BUILDING_DT`.
**Zašto stalan:** dok je `dt` pratio FPS, poslije istih 20 s je u zgradi bilo 24 % manje dima s 1/60 s nego s 1/15 s (GPU-008), pa scena nije izgledala isto na svakom računaru.

**Boje dima.** `Svaki izvor svoja boja` daje svakom izvoru boju koja se bira u panelu. Uz gustinu se nosi još jedno polje (boja puta
količina, i količina) istom advekcijom, pa se boje miješaju prema količini dima. Dim ispušten dok su boje isključene crta se
bojom iz taba `Prikaz`.

**Oblik izvora.** Kugla iz CPU verzije se vidjela kao lopta. Zadani oblik u `smoke_gpu_viz` je nizak plamen s nepravilnim rubom koji
se mijenja u simuliranom vremenu, iste ukupne količine. `Izvori kao kugle` vraća CPU oblik; `smoke_gpu_compare` koristi kuglu.

**Provjera bez miša:** `SMOKE_BUILDING_EDIT=1` dodaje, mijenja i briše predmete i ispisuje da li je solver to dobio;
`SMOKE_BUILDING_DRAG=30,2,250` vuče predmet broj 2 istim kodom kao miš. Ostale varijable su na vrhu `ReadDemoSettings`.

## 9. Brže crtanje dima (D34)

Slika se sastoji iz koraka simulacije i crtanja. Unutar zgrade je crtanje bilo sporije od simulacije, pa je ubrzano na dva načina. Oba su
uključena i mogu se isključiti u prozoru `GPU postavke` (ili `SMOKE_GPU_HALF=0`, `SMOKE_GPU_LIGHT=0`).

- **Pola rezolucije.** Dim se crta u zasebnu sliku s četvrtinom piksela, pa se spoji sa scenom (`viz/shaders/smoke_compose.frag`). Scena
  i panel ostaju u punoj rezoluciji. Pri spajanju se gleda udaljenost predmeta (joint bilateral upsampling, Kopf i dr. 2007), da se dim ispred
  stola i dim ispred zida iza njega ne pomiješaju u rub.
- **Svjetlo po ćeliji.** Prije je svaki uzorak na zraku sam išao prema svjetlu. Sada to jednom uradi `shaders/smoke_light.glsl` za svaku ćeliju, a
  crtanje čita gotov broj. Isti `GridKernel` kao u simulaciji, pa radi na oba puta.

Vrijeme cijele slike dok simulacija radi (PC-1, medijan 10 ponavljanja; sve u PERF_LOG.md, GPU-004):

| Pogled | Prije | Sada |
| :--- | ---: | ---: |
| zgrada, hodnik, dim u boji | 113,1 ms (9 FPS) | 43,8 ms (23 FPS) |
| zgrada, kuhinja | 78,8 ms (13 FPS) | 33,9 ms (29 FPS) |
| zgrada, izvana | 35,6 ms (28 FPS) | 30,3 ms (33 FPS) |
| kuća | 48,8 ms (20 FPS) | 22,2 ms (45 FPS) |

**Prazna zgrada (GPU-021).** Od `Reset` dok se prvi izvor ne upali dima sigurno nema, pa se ne crta (`BuildingScene::m_smokePossible`). Slika je ista, a cijela slika na PC-2 traje 11 do 13 % kraće. Simulacija radi i dalje, jer ventilatori i kanali pokreću zrak i bez dima.
Za poređenje: `SMOKE_BUILDING_SOURCES=0` (svi izvori ugašeni) i `SMOKE_BUILDING_DRAW_ALWAYS=1` (crtaj uvijek).

**Ovo nije ubrzanje simulacije.** S prema CPU-u se računa samo iz koraka (`smoke_gpu_compare`). FPS CPU i GPU programa se zato ne smije porediti kao
dokaz ubrzanja: GPU program sada i crta drugačije.

## 10. Vrata, procjepi i pogled odozgo (D35)

- **Vrata:** 13 kliznih vrata (svaka soba, stepenište na oba sprata, glavni ulaz), panel `Smoke`, tab `Zgrada`.
  `ObstacleGrid` ima jednu brzinu, pa se zajedno kreću samo vrata koja klize u istom smjeru; ostala čekaju. Dok se vuče
  namještaj, čekaju sva. Mjerni programi i dalje koriste samo stara protivpožarna vrata (`BuildingState::door`).
- **Procjep:** zatvorena vrata puštaju malo dima (`shaders/gap.glsl`, `smokegpu/Gap.h`). Za zrak i pritisak je krilo čvrsto.
  Dim i toplota se razmjenjuju između dvije ćelije zraka s obje strane, brzinom `v = sqrt(2 |b1 - b2| H)` (Bernoulli), kroz
  udio lica ćelije koji je stvarno otvoren (procjep / ćelija). `H` je visina iznad sredine vrata: gore dim izlazi, a ispod
  sredine ulazi čist zrak, pa odozdo dima nema. Koliko jedna strana izgubi, toliko druga dobije.
- **Ograničenja:** model je naš, nije iz rada. Sredina vrata kao neutralna ravan i procjep od 1 cm su izabrani, nisu
  mjereni. Procjep pokreće samo uzgon: ventilator uperen u zatvorena vrata ne gura dim kroz njega.
- **Pogled odozgo:** dugme `Odozgo` za svaki sprat. Ne crta se ništa iznad tog sprata; simulacija se ne mijenja.

Dim u hodniku prizemlja poslije 900 koraka (zbir gustine, jedno pokretanje, 240x64x192, PC-1):

| Vrata | Dim u hodniku |
| :--- | ---: |
| sva otvorena | 58 667 |
| sva zatvorena, bez procjepa | 28 |
| sva zatvorena, procjep 0,2 cm | 1 779 |
| sva zatvorena, procjep 1 cm (zadano) | 2 834 |
| sva zatvorena, procjep 5 cm | 3 597 |

**Šta nije uspjelo:** procjep kao porozna ćelija. Pritisak je vidi kao potpuno otvorenu i kroz nju tjera puni protok, pa je
i procjep od 0,2 cm puštao oko 60 % dima otvorenih vrata (35 906), i kad se brzina ili uzorak u njoj smanje.

## 11. Otvorena pitanja (odlučuje tim)

1. **Tolerancija** pri poređenju s CPU referencom: ugrađena je Erminova granica, L1 najviše 1e-5 na 10. koraku (odjeljak 2). Tim treba da je potvrdi.
2. **Na kojim računarima se mjeri.** Put `compute` traži računar s OpenGL 4.3, a Mac (PC-1) ga
   nema. S se računa prema CPU-u na istom računaru. Otisak GPU-a dodati u
   PERF_LOG.md, odjeljak 1.
3. **Red-black SOR i zidovi** (odjeljak 7): popravljen je samo GPU (D32). Popraviti i CPU ili navesti kao ograničenje? Prijedlog: ograničenje, jer se CPU dio ne mijenja do bodovanja (D28). **D30 i D32 mijenjaju rezultat; potvrdili su ih Adi 2026-12-25 i Ermin 2026-12-26**. CPU i dalje gubi dim uz zidove, pa se u scenama s
   preprekama poredi po CPU pravilu.
4. **Rjeđi korak simulacije.** Zgrada od 2026-12-24 ide stvarnom brzinom, sa 30 koraka u sekundi (D39, odjeljak "Vrijeme"). Između
   koraka bi se mogla prelivati gustina. Protiv: još jedna tekstura, a slike s korakom i bez njega
   ne traju isto. S se ne mijenja.
5. **Ubrzanje samog koraka** (advekcija, pritisak, prenos prepreka). Jedino ovo podiže S. Najviše posla i svaka izmjena traži provjeru prema CPU-u i
   mjerenje. Prvo izmjeriti po fazama na oba puta, jer se na jačoj grafičkoj usko grlo može promijeniti.

6. **Složenija scena: peć s dimnjakom.** Peć u dnevnoj sobi s vatrom kao izvorom, dimnjak kroz sprat i krov, i zaklopka u panelu: otvorena pušta dim
   napolje, zatvorena ga vraća u sobu. Kanal mora biti širok bar oko 0,5 m (ćelija je 0,1 m), a prostor simulacije viši za oko 1,6 m, jer sada
   završava na krovu: 25% više ćelija. Za: jasno pokazuje uzgon i prepreke. Protiv: sporiji korak; zgradu bez dimnjaka treba zadržati za mjerenja.
7. **Šta još uraditi**, predloženim redom:
   1. Windows: S zgrade je izmjeren i upisan (GPU-015); ostaje završiti provjeru ispod.
   2. Skaliranje: na PC-1 urađeno (GPU-005); ponoviti na PC-2.
   3. Vrijeme po fazama: na PC-1 (`fragment`) urađeno (GPU-006), pritisak je bio najsporiji i ubrzan je (D36, GPU-007). Ponoviti na PC-2 (`compute`), pa odlučiti o daljem ubrzanju (tačka 5).
   4. ~~Zadati toleranciju, pa da `smoke_gpu_compare` sam javi grešku~~ urađeno (tačka 1).
   5. Izvještaj i prezentacija: GPU dio, grafik S prema veličini mreže i slike scene.
   6. Tek onda dodaci: peć s dimnjakom, tačnija advekcija (MacCormack, [Crane07]) za oštriji dim.

8. ~~Stalan `dt` u prozoru zgrade~~ uvedeno: 1/30 s (D39). Ostaje da se na računaru s više od 30 FPS vidi trza li kretanje; ako trza, prelivati gustinu između dva koraka (tačka 4).

9. **Mnogo finija mreža na Windowsu (opcija, nije odlučeno).** Ćelija od 0,05 m, 480x128x384, oko 24 miliona ćelija, 8 puta više nego sada. Pokazala bi šta GPU može, a CPU ne. Računica, nije izmjereno: korak oko 40 ms
   ako vrijeme raste s brojem ćelija (4,81 ms na RTX 4060 Ti), CPU oko 0,56 s, i oko 2 GB memorije kartice. Protiv: vjerovatno ne bi stizala 30 koraka u sekundi. **Izmjereno 2026-12-26 (GPU-018):** korak 27,08 ms, `setObstacles` 33,83 ms; dobra za mjerenje, a za prozor ostaje premalo vremena za crtanje.
10. **Količina dima se ne čuva (opcija, nije odlučeno; GPU-014).** S ugašenim izvorima i jakim ventilatorom dima je poslije 20 s 8,7 % više. Uzrok nije pritisak, nego vjerovatno advekcija, koja uzima vrijednosti iz prethodnog položaja i ne
   garantuje isti zbir; CPU ima istu formulu. Mogućnosti: navesti kao ograničenje (prijedlog), ili poslije koraka pomnožiti gustinu tako da zbir ostane isti (samo GPU, mijenja rezultat i traži zbir cijelog polja u svakom koraku).

11. **Složenija scena (opcije, nije odlučeno).** Tema je dim, pa prednost imaju opcije koje pokazuju kretanje dima. Sve su samo u `GPU/`:
   - **Ventilacioni kanal (prijedlog):** kanal pod plafonom spaja sobe, s ventilatorom i otvorima, pa dim stigne u udaljenu sobu i kad su joj vrata zatvorena. Isti broj ćelija; kanal mora biti širok bar oko 0,5 m.
   - **Lift:** kabina je pomična prepreka koja gura dim između spratova. Traži otvor kroz spratove, a `ObstacleGrid` ima jednu brzinu, pa se kabina i vrata ne mogu kretati istovremeno u različitim smjerovima.
   - **Peć s dimnjakom:** tačka 6.
   - **Širenje vatre i prozor koji pukne od toplote:** namještaj postane novi izvor kad se zagrije. Manje vezano za temu, a granice bi bile naš izbor, ne fizika.

### Šta treba provjeriti na Windowsu (PC-2)

Ermin je 2026-12-24 potvrdio tačke 1, 2 i 4 i izmjerio S i faze. Dana 2026-12-26 su provjereni i vučenje (kroz `SMOKE_BUILDING_DRAG`), protivpožarna vrata, sva vrata zatvorena, pogled odozgo za oba sprata, promjena veličine prozora i korak na finijoj mreži (GPU-018). Ostaje: pravi miš, svaka vrata posebno, crtanje na finijoj mreži i trza li dim na 75 Hz.

1. `smoke_gpu_check` završi s kodom 0 i ispiše oba puta (`compute` i `fragment`).
2. `smoke_gpu_compare --put compute` i `--put fragment`: relativna L1 razlika reda 1e-5, kao na PC-1, bez NaN.
3. `smoke_gpu_viz`: tipke `1`, `2`, `3`; dugme `Smoke`; dodaj, povuci i obriši izvor, ventilator i namještaj; boje; svih 13 vrata, procjep, prozori i pogled odozgo.
4. Oba puta na istoj kartici: `smoke_gpu_compare --scena zgrada --koraci 200 --samo gpu --put compute`, pa `--put fragment`.
5. Crtanje (D34): uključi i isključi `Pola rezolucije` i `Svjetlo po celiji`, pogledaj ivice stola i zida; promijeni veličinu prozora.
6. ~~Ponoviti poslije D38~~ urađeno 2026-12-26 (GPU-015): `setObstacles` 13,93 → 4,87 ms.
7. Mjerenje po protokolu: GPU prema CPU-u **sa svim nitima** (`smoke_gpu_compare --scena zgrada`, sa `--samo gpu` i `--samo cpu`), `SMOKE_GPU_MEASURE=10`, i otisak GPU-a u PERF_LOG.md.

## 12. Struktura foldera

```
GPU/
  CMakeLists.txt            zaseban projekat (SmokeGpu), ne dodaje se u CPU build
  include/smokegpu/         javni interfejs: GpuSolver, GpuContext, PressureSettings, SourceColours, StageTiming
  src/                      GpuSolver, Multigrid, GpuContext, FieldTexture, GridKernel, StageTimer, GlStateGuard
  shaders/                  formule i omotači (GLSL), čitaju se u toku rada
  apps/gpu_check/           smoke_gpu_check (G0)
  apps/gpu_compare/         smoke_gpu_compare (G3)
  apps/gpu_pressure/        smoke_gpu_pressure (G5): greška prema vremenu za rješavače pritiska
  apps/gpu_duct/            smoke_gpu_duct (D43): protok i dim kroz ventilacioni kanal
  scenes/                   Building: opis zgrade (D31), za sliku i za mjerenja
  viz/                      smoke_gpu_viz (G4): zamjene za tri headera, crtanje dima u boji (shaders/), main.cpp i
                            zgrada: BuildingScene, BuildingObjects (predmeti i miš), BuildingSceneUI (panel)
  metal/                    bilješka zašto se Metal ne koristi (D29)
```

## 13. Ventilacioni kanal (D43, D44)

**Stanje:** urađeni su korak 1 (kanali, rešetke, izlaz napolje, dva režima), korak 2 (ventilator s krivom i trenje) korak 3 (hlađenje dima i zaklopke), korak 4 (panel, prikaz i demo) i korak 5 (mjerenje).

**Šta je to.** Dva prava kanala pod plafonom prizemlja, kroz zidove između soba i kroz istočni zid napolje. Unutra su 0,6 x 0,6 m, zidovi su 0,2 m. Opis je u `scenes/Building.h` (`buildingDucts`, `Ventilation`).

- **Odvod dima** (narandžast): usis je na čelu kanala u kuhinji, odmah pod plafonom; zatim rešetke u dnevnoj i ostavi.
- **Svjež zrak** (plav): iste sobe, u suprotnom smjeru.
- Iza rešetke u ostavi svaki kanal ima **klapnu** prema vani.

| Režim | Klapne | Ostava | Šta se dešava |
| :--- | :--- | :--- | :--- |
| Kruženje | zatvorene | otvorena | zrak kruži između kuhinje i ostave i nosi dim tamo |
| Odvod napolje | otvorene | zatvorena | dim izlazi iz zgrade, svjež zrak ulazi u kuhinju |

**Zašto dva kanala.** Zrak je u modelu nestišljiv (div u = 0), pa u zatvorenu sobu ne može ući ako nema kuda izaći. Procjepi oko vrata ne pomažu: kroz njih ide dim, ali ne i protok zraka (D35). Kad se drugi kanal zatvori, protok padne na najviše 2 %.

**Kako je povezano.** `buildingObstacles` prvo iskopa zrak kanala kroz zidove, pa oko njega upiše lim i zatvorene klapne kao čvrste ćelije. Sve mjere su umnošci od 0,2 m, pa padaju na cijele ćelije i na 0,1 i na 0,067 m. Dim vani blijedi kao
ispred prozora (`Outflow`). Kanal je zadano isključen, pa mjerni programi daju iste brojeve kao prije.

**U prozoru:** tab `Ventilacija`; pogled `Izlaz kanala`. Bez miša: `SMOKE_BUILDING_DUCT=1` (kruženje) ili `2` (odvod), `SMOKE_BUILDING_FINE=1` za mrežu od 0,067 m.

**Provjera: `smoke_gpu_duct`** (`--celija`, `--koraci`, `--sve da`, `--uglovi`, `--profil`). Sva vrata i prozori su zatvoreni. PC-1, put `fragment`, 900 koraka po 1/30 s, prosjek druge polovine:

| Mreža, režim (pritisak kao u prozoru) | Kroz odvod, m³/s | Kroz svjež zrak, m³/s | Razlika |
| :--- | ---: | ---: | ---: |
| 0,1 m, kruženje | 1,8783 | -1,8793 | 0,05 % |
| 0,1 m, odvod napolje | 1,8706 | -1,8617 | 0,48 % |
| 0,067 m, kruženje | 1,8870 | -1,8858 | 0,06 % |
| 0,067 m, odvod napolje | 1,8868 | -1,8859 | 0,05 % |

| Dim poslije 900 koraka, 0,1 m (zbir gustine) | Kuhinja | Dnevna | Ostava | Izašlo ukupno |
| :--- | ---: | ---: | ---: | ---: |
| bez kanala | 74 454 | 0 | 0 | – |
| kruženje | 34 672 | 0 | 34 030 | 0 |
| odvod napolje | 34 730 | 0 | 0 | 45 957 |

- **Granica je 5 %** (naš izbor) za razliku i za mirni dio kanala, bar 1 m od rešetki i krajeva ventilatora. Na samim krajevima ventilatora, gdje sila naglo počinje, protok odstupa do 5 %.
- **SOR sa 6 iteracija nije dovoljan** za dug, uzak kanal: u koraku 1 (sa starim ventilatorom) razlika je bila 11 %, s 40 iteracija 0,64 %. Zgrada s kanalom treba ostati na multigridu. S novim ventilatorom SOR nije mjeren.
- **Dim koji izađe se skoro ne vraća:** 0,19 % onoga što je izašlo, iako su otvori 2 m jedan od drugog.
- **U kuhinji** oba režima ostave isto dima, jer iz nje izvlače isto zraka; razlika je gdje dim završi.
- **Mlaz vani** udari u kraj mreže, 1 m iza zida, pa se na slici raširi u krug. To je granica mreže, ne fizika.

**Zašto je usis pod plafonom.** Prva verzija je imala rešetku u dnu kanala, na 2,2 m. Dim je pod plafonom, pa je kanal vukao skoro čist zrak: za 30 s je napolje izašlo 45 umjesto oko 14 000.

### Ventilator i trenje (korak 2)

**Šta je to.** Pravi ventilator gura jače kad je protok mali, a otpor kanala raste s kvadratom brzine. Protok se ustali tamo gdje su jednaki; to je radna tačka. Brzinu više ne biramo mi, nego je rezultat.

| Šta | Formula | Izvor |
| :--- | :--- | :--- |
| Ventilator | Δp = Δp₀ (1 − (Q/Qmax)²), Q ograničen na [0, Qmax] | FDS User Guide, „Fan Curves“; `hvac.f90`, `UPDATE_FAN` |
| Trenje | Δp = ½ (f L / D) ρ u² | FDS Technical Reference Guide 6.9.1 (NIST SP 1018-1), jedn. 11.3 i 11.8 |
| f | Zigrang–Sylvester za Colebrookovu jednačinu | isto, jedn. 11.9 |

| Vrijednost | Izvor |
| :--- | :--- |
| Qmax = 2,088 m³/s, ρ = 1,204 kg/m³ | list ventilatora Systemair MUB 042 500EV, 230 V (kućište 0,69 m) |
| Δp₀ = 511 Pa | očitano s krive u istom listu; parabola od stvarne krive odstupa najviše 43 Pa |
| hrapavost 0,09 mm | ASHRAE, pocinčani lim (iz sekundarnog izvora; original nije provjeren). S 0,15 mm protok se mijenja za manje od 0,1 % |
| ν = 1,516·10⁻⁵ m²/s | Çengel, tabela A-9, 20 °C (tabele ispod su s 1,506·10⁻⁵; razlika je u trećoj cifri) |

**Kako je povezano.** `buildingDuctAir` opiše oba kanala, a `GpuSolver::ducts()` ih da shaderu `shaders/ducts.glsl`, koji je dio sila (`forces.glsl`, varijanta `DUCTS`). GPU ništa ne šalje nazad procesoru. Bez kanala se koristi stari shader, pa su
brojevi isti. Ulaze i izlaze kanala ne dodajemo kao gubitak, jer ih mreža već računa.

- **Trenje** se računa po ćeliji, implicitno.
- **Ventilator** gura sve svoje ćelije isto, prema prosječnoj brzini presjeka 1 m ispred sebe. Kad je protok čitao iz svoje sredine, greška pritiska je bila 12 do 21 %: tamo mreža talasa, a 1 % greške u Q je oko 8 Pa.
- **Sila je na 2 m, a ne na 1 m.** Zrak se pomjeri prije nego što se pritisak riješi, pa se izgubi oko dt²·a/L sile (a = ubrzanje, L = dužina): na 1 m je izmjereno 11 do 12 %, na 2 m oko 2 %.
- **Pojačanje vrtloga je u kanalima ugašeno.** To je umjetna sila i gura i duž kanala: gubitak je s njom bio 0,62 umjesto 0,46 Pa/m.

**Provjera** (`smoke_gpu_duct`, tačke 1 i 3; granice 5 % i 10 % su naš izbor):

| | 0,1 m | 0,067 m |
| :--- | ---: | ---: |
| Pritisak preko ventilatora, odvod: izmjeren / po krivoj | 98,5 / 100,9 Pa | 91,5 / 93,7 Pa |
| Pritisak preko ventilatora, kruženje: izmjeren / po krivoj | 95,4 / 97,5 Pa | 91,9 / 93,6 Pa |
| Trenje: izmjereno / po formuli | 0,456 / 0,452 Pa/m | 0,464 / 0,460 Pa/m |
| Protok u odvodu: simulacija / ručni račun | 1,871 / 1,941 m³/s | 1,887 / 1,941 m³/s |

Trenje je razlika između kanala s trenjem i istog kanala bez trenja, i to u p + ρ⟨u²⟩: sam pritisak se mijenja i zato što se brzina iza ventilatora izravnava. Ručni račun ima samo trenje, ulaze (K = 0,5) i izlaze (K = 1,0; ASHRAE 1-1 i 2-1), bez
skretanja kod rešetki, pa je njegov protok 3 do 4 % veći.

**Šta model nema:** gustina zraka u kanalu je stalna (FDS pritisak ventilatora množi s gustinom vrućeg dima), a ugašen ventilator ne pruža otpor.

### Drugi ventilator, u kanalu za svježi zrak

**Zašto.** Adi je u prozoru, u odvodu, vidio dim i na otvoru za svježi zrak. Taj kanal nije imao svoj ventilator: s otvorenim vratima kuhinja uzima zrak kroz njih, pa je kroz kanal ulazilo samo oko 0,14 m³/s.

**Šta je dodano.** U odvodu još jedan isti ventilator (`kFreshFanFrom`, `kFreshFanTo`) gura zrak kroz taj kanal prema kuhinji. U kruženju ne radi.

| Otvorena vrata, 900 koraka, 0,1 m, Mac (`--samo vrata`) | Kroz svjež zrak ulazi | Dim izašao odvodom | Dim izašao kroz svjež zrak |
| :--- | ---: | ---: | ---: |
| bez drugog ventilatora | 0,135 m³/s | 57 927 | 0 |
| s njim | 1,953 m³/s | 44 600 | 0 |

- **Uzrok nije potvrđen.** Dim na tom otvoru nije ponovljen: ni s otvorenim vratima, ni s ventilatorima u sobama, ni s ugašenim ventilatorom u kanalu, ni poslije prelaska s kruženja. Postavke tog prozora nisu bile vidljive.
- Odvodom je u ovom pokretanju izašlo manje dima nego bez drugog ventilatora. Uzrok nije ispitan.
- Brojevi za odvod napolje u ostalim tabelama su s jednim ventilatorom. S dva su u tabeli „Provjera na Windowsu“.

### Hlađenje i zaklopke (korak 3)

**Hlađenje** (`shaders/duct_cooling.glsl`). Dim uz hladan lim gubi toplotu: dT/dt = −k (T − T_amb), k = 4h / (ρ c_p D). Koeficijent h je po Dittus–Boelteru za hlađenje, h D / λ = 0,023 Re^0,8 Pr^0,3 (Re > 10 000), a svojstva zraka su iz tabele
Çengel A-9. Brzina je ona iz ćelije, pa se k ne bira. Radi samo na ćelijama kanala, poslije advekcije.

**Zaklopke** su u oba kanala, u zidu kuhinje (`Damper`, `Ventilation`). U kruženju su protivpožarne: osigurač ih zatvori na **72 °C** (Swegon FD25, TROX FKRS-EU) i ostaju zatvorene dok ih neko ne otvori. U odvodu ostaju otvorene, jer po
EN 12101-8 zaklopke koje služe prostoru s požarom ne smiju zaustaviti odvod.

**Stepeni.** Temperatura u solveru nema jedinicu, ali uzgon je ubrzanje, a za topao zrak ono je g (T − T₀) / T₀. Iz toga je 1 jedinica ≈ 67 °C iznad 20 °C (`buildingCelsius`). Važi za umjerene temperature, ne u plamenu.

**Čitanje temperature** (`src/TemperatureProbes`, `GpuSolver::setProbes`): svakih 10 koraka GPU kopira dvije ćelije u bafer, a procesor ih uzme u nekom kasnijem koraku, kad stignu. Procesor ne čeka.

**Naš izbor, nije iz izvora:** osigurač je pod plafonom kanala, odmah ispred zaklopke; jedan osigurač zatvara obje zaklopke, jer bi dim inače išao kroz drugi kanal; ventilator tada stane; osigurač reaguje odmah, a stvarni kasni jer se mora zagrijati;
lim ostaje na sobnoj temperaturi (po procjeni bi se lim od 1 mm zagrijao za oko 4 minute).

**Provjera** (`smoke_gpu_duct`, tačke 4, 6 i 7):

| | 0,1 m | 0,067 m |
| :--- | ---: | ---: |
| Izgubljena toplota na 17 m: izmjereno / po formuli | 24,2 / 24,5 % | 24,3 / 24,5 % |
| Kruženje, dvostruka toplota vatre: zaklopke se zatvore | u 2,7 s, na 76 °C | u 2,7 s, na 73 °C |
| Odvod, dvostruka toplota: osigurač najviše / zaklopke | 124 °C / otvorene | 155 °C / otvorene |
| Zatvorene od početka, 30 s: dim u kuhinji / iza zaklopki | 75 354 / 0 | 251 984 / 0 |
| Čitanja temperature koja se slažu sa stvarnom vrijednošću | 94 od 94 | 93 od 93 |

- **Hlađenje** je mjereno kao toplota / dim na dva presjeka: isti zrak nosi oboje, a hladi se samo toplota. Kolebanje vatre zato ispada iz računa.
- **Sa zadanom vatrom osigurač je na granici praga.** Na 0,1 m se zatvorio poslije 3,1 s (73 °C), u prozoru poslije 4,4 s, a na 0,067 m za 30 s nije: najviše 69 °C. Test zato koristi dvostruku toplotu. Ko želi gledati kako dim kruži, bira
  `Otvorene`.
- **Poslije zatvaranja** količina dima iza zaklopki se mijenja za nekoliko procenata gore i dole (0,1 m: 1 091 → 1 168), iako kroz njih ništa ne prolazi: advekcija ne čuva količinu tačno.
- `--samo protok|geometrija|dim|zaklopke|vrata|citanje` pokreće samo jedan dio.

### Zrak kroz uglove prepreka (D44)

**Problem.** U odvodu je izlazilo 14 do 16 % više zraka nego što ulazi, i s više ciklusa pritiska. Ćelija zida na uglu ima zrak s dvije strane, a pravilo za zidove (OBSTACLES.md, odjeljak 4) uzme prosjek onoga što svaka strana traži. Zbog toga brzina
na licu te ćelije nije nula i zrak prolazi kroz ugao. Na oštroj ivici kanala, gdje zrak usisava, to je oko 0,075 od 0,5 m³/s (mjereno sa starim ventilatorom, kao i 14 do 16 %).

**Rješenje.** Svaka komponenta brzine se uzima samo od susjeda po toj osi (`shaders/solid_rule.glsl`, varijanta `CORNERS_BY_AXIS`). Tada je protok kroz svako lice zida tačno nula (izmjereno po dijelovima zgrade).

**Gdje važi.** Mijenja rezultat, pa je opcija `GpuSolver::setCornersByAxis`, zadano isključena; prozor zgrade je uključi samo kad su uključeni kanali. CPU ima staro pravilo i ne mijenja se (D28). Korak ne usporava mjerljivo (GPU-020).

### Panel, prikaz i demo (korak 4)

**Šta je to.** Tab `Ventilacija` u prozoru zgrade: režim, rešetke, zaklopke, temperatura kod osigurača, i uživo **protok** svakog kanala i **pritisak** njegovog ventilatora.

- **Protok** se čita kao temperatura, bez čekanja (`TemperatureProbes`, `GpuSolver::ductFlows`): svakih 10 koraka GPU kopira brzinu u dva presjeka gdje je čita i ventilator (`DuctAir::flowAt`), pa je protok njihov prosjek puta površina. Broj zato kasni nekoliko koraka.
- **Pritisak** se ne mjeri, nego ga za taj protok daje kriva ventilatora (`fanPressureAt`, ista formula kao u `ducts.glsl`).
- **U kanalu su nacrtani** ventilator (zelen se okreće, siv stoji) i zaklopke (zelena je otvorena, crvena zatvorena). To je samo crtanje; brzina okretanja je odabrana okom.
- **Demo** (dugme, ili `SMOKE_BUILDING_DEMO=1`) počinje ispočetka, zatvori vrata i prozore prizemlja i pojača vatru na 20/s: kruženje → osigurač zatvori zaklopke → poslije 6 s odvod napolje. Na kraju vrati staru toplotu izvora, a vrata ostaju zatvorena.

**Provjera** (`smoke_gpu_duct --samo citanje`, tačka 9): svaki pročitani protok mora biti protok nekog od prethodnih koraka. Prolazi na obje mreže. Panel i demo su gledani na snimcima ekrana, ne mišem.

### Provjera na Windowsu (PC-2, put `compute`, 2026-12-27)

`smoke_gpu_duct`, sve tačke, prolazi na 0,1 i 0,067 m, i 1 do 7 s dva ventilatora:

| | 0,1 m | 0,067 m |
| :--- | ---: | ---: |
| Odvod napolje: izlazi / ulazi | 1,974 / 1,966 m³/s | 1,983 / 1,981 m³/s |
| Pritisak preko ventilatora, odvod: izmjeren / po krivoj | 53,6 / 54,1 Pa | 49,9 / 50,0 Pa |
| Izgubljena toplota na 17 m: izmjereno / po formuli | 24,0 / 24,3 % | 24,1 / 24,3 % |
| Dim koji se vrati sa svježim zrakom | 0,48 % | 0,06 % |
| Otvorena vrata, gori i ostava, njene rešetke otvorene: dim kroz svjež zrak napolje | 0 | 0 |

Zadnji red je slučaj koji nije bio isproban. Dim na otvoru za svjež zrak ni tada nije ponovljen, pa uzrok onoga što je Adi vidio ostaje nepoznat.

**Korak 5, mjerenje** (GPU-020, GPU-022): na PC-2 ni D44, ni kanali, ni čitanje protoka ne usporavaju korak zgrade mjerljivo.

### Kanali na spratu: isprobani, nisu na ovoj grani

Traženo je da u hodniku sprata ostane **manje** dima nego bez kanala. Isprobano je više rasporeda sa po dva kanala. Lim ne propušta i izlazi koliko i ulazi, ali taj uslov ne prolazi pouzdano. Najbolji raspored (oba kroz istočni zid, odvod s 30 % snage
svježeg zraka, prozor ispod njih zatvoren), prosjek od 45. do 90. sekunde:

| Vatra | 0,1 m: bez kanala → s njima | 0,067 m: bez kanala → s njima |
| :--- | ---: | ---: |
| kuhinja | 176 → 68 | 475 → 1 627 |
| ured | 576 → 500 | 1 467 → 2 483 |

Na finijoj mreži je dima više, pa se dobitku na 0,1 m ne može vjerovati. Kod je na grani `feature/gpu-kanali-sprat`; o nastavku odlučuje tim.

### Zgrada na 0,067 m je bila nestabilna

S jednim ciklusom multigrida brzina zraka je do 30. koraka skočila na 31 m/s umjesto oko 7, i **bez kanala**; s kanalom na 77 m/s. S dva ciklusa je mirno (1 200 koraka, najviše 7,9 m/s, sa starim ventilatorom), pa prozor na toj mreži sada sam uzme 2 ciklusa
(`buildingCycles`). Uzrok nije ispitan. Mreža od 0,1 m nije imala grešku, a mjerenja na finijoj mreži (GPU-018) koriste SOR, pa ih ovo ne dira.
