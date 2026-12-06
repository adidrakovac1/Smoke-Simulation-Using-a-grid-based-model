# PROFILE: hardver i profil serijske verzije (M4d)

Ovaj dokument odgovara na pitanje **gdje procesor troši vrijeme i zašto** (keš promašaji, grananja, zastoji),
a ne koliko je nešto brže. Zaključci o brzini ostaju na S i Δ iz [PERF_LOG.md](PERF_LOG.md) (protokol D10).
Radni plan: [EXECUTION_PLAN.md](EXECUTION_PLAN.md), faze P0 i P1.

Stanje (2026-11-12): dodan profil s preprekama (odjeljak 6). Stanje (2026-11-11): P0 i P1 su urađeni, prvo s **vremenskim uzorkovanjem (TBP)**, a poslije isključenja WSL2 i
s **hardverskim brojačima (EBP)**. IBS nije dostupan (odjeljak 3.3). Odgovori na hipoteze su u odjeljku 4.3;
H2 ostaje otvorena. HTML izvještaji: `perf/uprof/report_v1.html` (sesije do 2026-11-15, ranije `report.html`) i
`perf/uprof/report_v2.html` (sve sesije, s verzijama D19 i D20 od 2026-11-17; odjeljak 3.4).

---

## 1. Hardver i softver (PC-2)

| Šta | Vrijednost | Odakle je podatak |
| :--- | :--- | :--- |
| Procesor | AMD Ryzen 5 5500 (Zen 3, "Cezanne"), porodica 25 (0x19), model 80 (0x50), stepping 0 | `smoke_bench --hwinfo` (CPUID) |
| Jezgara / niti | 6 / 12 (SMT) | `Win32_Processor`, CPUID |
| Nazivni takt | 3600 MHz | `Win32_Processor.MaxClockSpeed` |
| Skupovi instrukcija | SSE4.2 da, AVX da, AVX2 da, FMA da, AVX-512 ne | `smoke_bench --hwinfo` |
| L1 podaci / instrukcije | 32 KiB / 32 KiB po jezgru, 8 puteva, linija 64 B | CPUID 0x8000001D |
| L2 | 512 KiB po jezgru (ukupno 6 × 512 KiB), 8 puteva | CPUID 0x8000001D |
| L3 | 16 MiB, zajednički za svih 6 jezgara, 16 puteva | CPUID 0x8000001D |
| RAM | 32 GiB: 2 × 16 GiB DDR4, Kingston KF3200C16D4/16GX, po jedan modul u kanalu A i B (dvokanalno) | `Win32_PhysicalMemory` |
| Brzina RAM-a | **2400 MT/s** (podešeno; moduli su predviđeni za 3200 uz XMP profil, koji nije uključen) | `Win32_PhysicalMemory.ConfiguredClockSpeed` |
| Matična ploča / BIOS | MSI B450M PRO-VDH MAX (MS-7A38), BIOS B.I0 (2023-04-27) | `Win32_BaseBoard`, `Win32_BIOS` |
| Operativni sistem | Windows 11 Pro 26H2, build 10.0.26300, 64-bit | `Win32_OperatingSystem` |
| Plan napajanja | High performance | `powercfg /getactivescheme` |
| Kompajler | g++ 16.2.0 (MSYS2 UCRT64, Rev4), CMake 4.5.0-rc3, MinGW Makefiles | `g++ --version`, `cmake --version` |
| Opcije gradnje | Release `-O3 -DNDEBUG`; po fajlu: `Projection_avx2.cpp -mavx2`, `Advection_avx2.cpp -mavx2 -fvect-cost-model=unlimited`, `Forces_avx2.cpp -mavx2 -fno-math-errno`, `Forces.cpp -fno-math-errno` | `smoke_bench --hwinfo` |

**Šta ove veličine znače za naš solver.** Jedno polje (`float`, s ghost slojem i poravnatim redovima) zauzima
0.18 MiB na 32³, 1.20 MiB na 64³, 3.81 MiB na 96³ i 8.77 MiB na 128³. Jacobi iteracija radi nad tri polja
(stari pritisak, divergencija, novi pritisak):

| Mreža | Tri polja Jacobija | Gdje staje |
| :--- | ---: | :--- |
| 32³ | 0.53 MiB | L2 (512 KiB) na granici, sigurno u L3 |
| 64³ | 3.6 MiB | L3 |
| 96³ | 11.4 MiB | L3 (16 MiB), ali ga većim dijelom puni |
| 128³ | 26.3 MiB | **ne staje u L3**, svaka iteracija ide u RAM |

Veličine polja su izračunate iz dimenzija (`(nx+2)` zaokruženo na 8, puta `(ny+2)(nz+2)`, puta 4 B), nisu mjerene.

### Kako se ponovo dobije ova tabela

```
Solver\build\smoke_bench.exe --hwinfo
Get-CimInstance Win32_PhysicalMemory | Select BankLabel,Capacity,Speed,ConfiguredClockSpeed,PartNumber
Get-CimInstance Win32_Processor | Select Name,NumberOfCores,NumberOfLogicalProcessors,MaxClockSpeed
powercfg /getactivescheme
```

`--hwinfo` čita procesor instrukcijom **CPUID**: program upiše broj "lista" u registar EAX, a procesor u
EAX, EBX, ECX i EDX vrati podatke o sebi (ime, porodica, podržane instrukcije, keševi). Tip i brzinu RAM-a
program ne može pročitati; to zna samo BIOS (SMBIOS tabela), a Windows je izlaže kroz `Win32_PhysicalMemory`.

---

## 2. Propusnost memorije i efikasnost E

### 2.1 Teorijski maksimum

Jedan DDR4 kanal prenosi 8 bajta po prenosu. Na 2400 MT/s to je 2400·10⁶ × 8 B = 19.2 GB/s po kanalu, pa je
za dva kanala **38.4 GB/s**. (Uz XMP na 3200 MT/s bilo bi 51.2 GB/s; taj broj je ranije stajao u PERF_LOG-u
kao pretpostavka.) Stvarni programi dostižu manje od teorijskog maksimuma.

### 2.2 Greška u staroj kalibraciji i ispravka (2026-11-11)

`smoke_bench --calibrate` mjeri "triad" (jezgro iz testa STREAM): `a[i] = b[i] + s·c[i]` nad nizovima mnogo
većim od keša.

- **Šta je bilo pogrešno.** Stari kod je isti triad izvršavao 6 puta, a `b` i `c` se nisu mijenjali. Svih 6
  prolaza upisuje iste vrijednosti u `a`, pa je kompajler zakonito ostavio **samo jedan prolaz** (u asembleru
  je između dva očitanja sata bila jedna petlja), a program je računao bajte za 6. Rezultat je bio 6 puta
  prevelik: 88 do 107 GB/s.
- **Ispravka.** Tri niza sada rotiraju uloge: svaki prolaz čita niz koji je prethodni prolaz upisao, pa se
  nijedan ne može izbaciti. Jezgro je zasebna funkcija `triadPass` koja se ne ugrađuje (noinline).
- **Provjera u binarnom fajlu.** `objdump -d Solver/build/smoke_bench.exe` pokazuje funkciju `triadPass`
  (petlja `movups, movups, mulps, addps, movups`) i petlju u `main` koja je poziva 6 puta (`call triadPass`,
  `sub $1, %r9d`, `jne`), uz zamjenu tri pokazivača između poziva.
- **Rezultat poslije ispravke** (5 pokretanja, svako je medijan 5 mjerenja po 6 prolaza):
  17.13, 18.49, 17.89, 18.07, 16.96 GB/s; **medijan 17.9 GB/s**, raspon 1.5 GB/s.

Dva načina brojanja bajta, oba se ispisuju:

| Ispis | Šta broji | Vrijednost (medijan) |
| :--- | :--- | ---: |
| `memory_triad_GB_s` | 2 čitanja + 1 upis po elementu (dogovor iz testa STREAM) | 17.9 GB/s |
| `memory_triad_bus_GB_s` | 3 čitanja + 1 upis: prije običnog upisa procesor prvo učita liniju keša u koju piše ("write allocate") | 23.8 GB/s |

Oba su ispod teorijskih 38.4 GB/s (47% odnosno 62%), što je uobičajeno za jednu nit. Faktor 4/3 je model
(obični upisi, bez "non-temporal" instrukcija; u asembleru je upis `movups`, ne `movntps`), nije posebno mjeren.

### 2.3 Efikasnost memorije E za Jacobi

`E = postignuta GB/s jezgra / izmjerena GB/s računara` (OPTIMIZATION.md, odjeljak 5.1). Jedno orijentaciono
mjerenje 2026-11-11 (`smoke_bench`, 100 koraka + 10 zagrijavanja, K = 40; triad u istoj sesiji 18.29 GB/s;
računar nije bio posebno umiren, pa ovo **nije** mjerenje po protokolu D10):

| Mreža | Jacobi iteracija, medijan (ms) | GB/s (12 B po ćeliji) | **E** | GB/s (32 B po ćeliji) |
| :--- | ---: | ---: | ---: | ---: |
| 32³ | 0.00966 | 40.7 | 2.23 | 108.5 |
| 64³ | 0.0738 | 42.6 | 2.33 | 113.7 |
| 96³ | 0.287 | 37.0 | 2.02 | 98.7 |
| 128³ | 1.465 | 17.2 | **0.94** | 45.8 |

- **12 B po ćeliji** je isti dogovor kao kod triada: po iteraciji se iz memorije jednom čita stari pritisak,
  jednom divergencija i jednom piše novi pritisak. Šest susjeda pritiska su ista tri sloja koja su već u kešu.
- **32 B po ćeliji** je model iz VERIFICATION.md, odjeljak 4.4 (7 čitanja + 1 upis, bez keša). On broji svako
  čitanje susjeda kao promet memorije, pa daje prevelike brojeve; naveden je radi veze sa starijim unosima.
- Vrijeme Jacobi iteracije uključuje i `setBoundary` poslije iteracije.

**Tumačenje.** Na 32³ do 96³ je E oko 2: polja su u kešu (tabela u odjeljku 1), pa jezgro radi brže nego što
RAM može isporučiti i nije ograničeno memorijom. Na 128³ je **E ≈ 0.94**: Jacobi prenosi podatke gotovo
tačno onoliko brzo koliko ovaj računar može (triad), dakle ograničen je propusnošću memorije. To je prvi
dokaz za hipotezu H1 (odjeljak 4); brojači iz uProf-a je trebaju potvrditi ili oboriti.

---

## 3. Kako je profilirano (P1)

### 3.1 Profilna gradnja (urađeno 2026-11-11)

```
cmake -S Solver -B Solver/build-prof -G "MinGW Makefiles" -DSMOKE_PROFILE_BUILD=ON
cmake --build Solver/build-prof --parallel
```

To su iste Release opcije (`-O3 -DNDEBUG` i opcije po fajlu) plus:

- `-g`: simboli za debug (DWARF). Po njima profiler iz adrese instrukcije nalazi ime funkcije i liniju koda.
  Sam `-g` ne mijenja generisane instrukcije.
- `-fno-omit-frame-pointer`: registar RBP ostaje pokazivač okvira funkcije, pa profiler može pratiti ko je koga
  pozvao. Cijena je jedan registar manje za kompajler, pa kod **nije** potpuno isti kao u običnoj gradnji.

Zato ova gradnja služi samo za **nalaženje mjesta**; S i Δ se uvijek mjere na običnom Releaseu (`Solver/build`).
Provjera: 48/48 testova i `smoke_bench --verify` bit po bit isto i u profilnoj gradnji.

### 3.2 Radno opterećenje: `smoke_prof` (urađeno 2026-11-11)

Profiler koji uzorkuje prekida program mnogo puta u sekundi i bilježi koja se instrukcija izvršavala. Da u
vrućim jezgrima bude dovoljno uzoraka, `smoke_prof` (`Solver/apps/smoke_prof/main.cpp`) prvo razvije stvarno
strujanje (100 cijelih koraka, kao referentni scenarij), a zatim zadani broj sekundi ponavlja jednu vrstu
posla, bez ispisa u toku rada. Poziva iste funkcije faza kao `SmokeSolver::step` (`Solver/src/stages/Stages.h`).

| `--stage` | Šta se ponavlja | Jedno "ponavljanje" |
| :--- | :--- | :--- |
| `all` | cijeli korak, istim redom kao `SmokeSolver::step`; svakih 300 koraka kreće od prazne kutije (`--reset-every`), da strujanje ostane kao u podešenom scenariju | jedan korak |
| `jacobi` | rješavanje pritiska kao u `project()`: `p = 0`, pa K iteracija, svaka sa `setBoundary`; divergencija je izračunata jednom | jedna Jacobi iteracija |
| `advect` | obje advekcije jednog koraka (u, v, w, pa gustina i temperatura), uvijek iz istih razvijenih polja u rezervna polja | pet advektiranih polja |
| `forces` | uzgon i vorticity confinement; prije svakog poziva brzina se vraća na razvijenu (`memcpy`), inače bi rasla bez granice | jedan poziv `applyForces` |

**Izbor verzije (od 2026-11-15).** `--version m4|m3auto|m3` (samo uz `--stage all`, bez prepreke) bira koji kod radi
mjerene korake: `m4` je sadašnji optimizirani solver (zadano), `m3auto` je M3 korak (commit `73ceb9e`) sa zadanim
opcijama kompajlera (kao B1), a `m3` isti M3 korak preveden bez vektorizacije, tj. naivna verzija (kao B0). M3 kod
je onaj iz `smoke_demo` (`Solver/demo/M3Solver.inc`, `m3_b0.cpp`, `m3_b1.cpp`). Razvoj strujanja (100 koraka) uvijek
radi `m4`: sve tri verzije daju bit po bit ista polja (`Solver/tests/test_demo_versions.cpp`), pa se razlikuju samo
mjereni koraci, a kašnjenje početka uzorkovanja ostaje isto za sve verzije.

Primjer: `Solver\build-prof\smoke_prof.exe --grid 128 --seconds 20 --stage jacobi`. Na kraju ispisuje trajanje,
broj ponavljanja i ms po ponavljanju. Kratka proba na 64³ (2 s, obična gradnja): cijeli korak 8.3 ms, Jacobi
iteracija 0.080 ms, advekcija 3.5 ms, sile 0.88 ms (uključuje `memcpy`); to su probe da program radi, ne mjerenja.

### 3.3 AMD uProf: šta radi, a šta ne (2026-11-11)

- **Verzija:** AMD uProf 6.0.1520, `C:\Program Files\AMD\AMDuProf\bin\AMDuProfCLI.exe`. Prepoznaje procesor
  (porodica 0x19, model 0x50) i ima 6 brojača po jezgru (`AMDuProfCLI info --system`).
- **Simboli:** imena funkcija iz g++ simbola (DWARF) se prikazuju ispravno, uključujući funkcije iz anonimnog
  namespacea (`advectRow3`, `vorticityRow`). Rezervni put s clangom i PDB-om nije bio potreban.
- **Radi: vremensko uzorkovanje (TBP).** Svake 1 ms profiler zapiše koja se instrukcija izvršavala. Daje vrijeme
  po funkciji i raspodjelu uzoraka po instrukciji.
- **Prvi pokušaj: hardverski brojači (EBP) nisu radili.** `collect --config assess_ext` je vraćao
  *"Only timer-based profiling (TBP) is available when WSL2 is enabled."* Zato je prvi krug urađen samo s TBP-om.
- **Poslije isključenja WSL2 i restarta (2026-11-11, navečer): EBP radi.** Ermin je isključio Windows komponente
  WSL, Virtual Machine Platform, Hyper-V i Hypervisor Platform. `info --system` sada daje `Core PMC: Yes (6
  counters per core)` i `EBP Supported: Yes`, a `collect --config assess_ext` skuplja brojače bez upozorenja.
- **Hipervizor je i dalje aktivan** (`Hypervisor Enabled: Yes`, u izvještaju `Virtual Machine: Yes`). Drži ga
  VBS (Virtualization Based Security, `Win32_DeviceGuard.VirtualizationBasedSecurityStatus = 2`), sigurnosna
  funkcija Windowsa koja sama pokreće Hyper-V hipervizor. Windows tada radi kao korijenska particija iznad
  hipervizora; brojači po jezgru su dostupni, ali **IBS nije** (`IBS: No`). IBS (Instruction Based Sampling) je
  AMD-ov precizniji način uzorkovanja koji uzorak veže za tačnu instrukciju, bez skida. Za njega bi trebalo
  ugasiti i VBS (administrator i restart; odluka je Erminova). Nije urađeno.
- **Samo korisnički način rada.** Bez administratorskih prava uProf skuplja uzorke samo iz korisničkog koda
  (`User: True, OS: False` u tabeli događaja). Solver cijeli radi u korisničkom načinu.
- **Šta `assess_ext` mjeri.** 19 događaja na 6 brojača, pa ih uProf mijenja u toku rada (multipleksiranje):
  cikluse, izvršene instrukcije, grananja i pogrešna grananja, pristupe L1 kešu, punjenja L1 iz L2 / L3 / RAM-a,
  neporavnata čitanja, sukobe upisa i čitanja. Iz njih računa izvedene kolone (CPI, "PTI" = na 1000 instrukcija).
  Brojači za L3 i memorijski kontroler (`L3 PMC`, `UMC PMC`) nisu dostupni, pa L3 promašaje vidimo samo posredno,
  kroz punjenja L1 iz RAM-a.
- **Profiler usporava program.** Pod `assess_ext` je `smoke_prof` sporiji nego pod TBP-om (npr. cijeli korak na
  64³: 10.9 ms prema 7.7 ms). Zato iz ovih sesija čitamo **omjere** (CPI, postoci, PTI), a ne vremena.
- **Pomoć u konzoli:** `AMDuProfCLI <komanda> --help` čeka pritisak tipke, pa se u skripti ne može čitati.
  Isti tekst je u `C:\Program Files\AMD\AMDuProf\bin\Help\text\*.txt`.

### 3.4 Skupljanje i izvještaj

```
perf/uprof/collect.sh tbp                 # 64³ i 128³, faze all / jacobi / advect / forces, po 20 s
perf/uprof/collect.sh ebp assess_ext      # isto, s hardverskim brojačima
perf/uprof/collect.sh inst inst_access 10 # keš instrukcija i ITLB (frontend), po 10 s
python tools/uprof_report.py perf/uprof/2026-11-11_tbp perf/uprof/2026-11-11_ebp perf/uprof/2026-11-11_inst     perf/uprof/2026-11-12_obs_none_tbp perf/uprof/2026-11-12_obs_none_ebp     perf/uprof/2026-11-12_obs_sphere_tbp perf/uprof/2026-11-12_obs_sphere_ebp     perf/uprof/2026-11-12_obs_blanket_tbp perf/uprof/2026-11-12_obs_blanket_ebp -o perf/uprof/report.html
python tools/uprof_report.py perf/uprof/2026-11-11_ebp --summary    # tekst: faze, brojači i instrukcije po funkciji

# report_v2.html (2026-11-17): sve sesije, i Release sesije D19/D20 (imena funkcija iz tabele simbola .exe preko nm)
python tools/uprof_report.py $(ls -d perf/uprof/2026-*) -o perf/uprof/report_v2.html
# D19/D20 sesije: Release smoke_prof, verzija d19 s opcijama (odjeljak 3.4, PERF_LOG.md P-004/P-005)
PROF=Solver/build/smoke_prof.exe STAGES=all VERSION=d19 THREADS=6 EXTRA="--warm --iters 6 --solver rbgs --omega 1.5 --block" \
  perf/uprof/collect.sh d20cpi_rb15w6_block_ebp assess_ext 15

# verzije (odjeljak 7): isti posao, tri verzije koda; oznaka foldera mora biti ver_<verzija>_tbp / _ebp
for v in m3 m3auto m4; do
  VERSION=$v STAGES=all perf/uprof/collect.sh ver_${v}_tbp tbp 20
  VERSION=$v STAGES=all perf/uprof/collect.sh ver_${v}_ebp assess_ext 20
done
```

**Izvještaj od 2026-11-30** (kartice "Testovi kroz sva tri nivoa" i "Korištenje SIMD i OMP", finalna verzija označena bojom teksta;
`tools/uprof_report_extra.py`). Stare sesije se **prepisuju iz postojećeg HTML-a** (`--reuse`), jer se imena funkcija Release
sesija čitaju iz `.exe` fajla, a on se ponovnom gradnjom mijenja. Zbog toga su imena i faze u sesijama `2026-11-17_d19cmp_*`
pogrešni još od prvog `report_v2.html` (stranica to piše); zbirni brojevi tih sesija ne zavise od imena. Komanda iznad,
koja čita sve foldere ponovo, se više ne koristi.

```
python tools/uprof_report.py perf/uprof/2026-11-30_nivoi_tbp perf/uprof/2026-11-30_nivoi_ebp --reuse perf/uprof/report_v2.html   --levels perf/rounds/2026-11-30_nivoi -o perf/uprof/report_v2.html
```

**Izvještaj od 2026-12-06 (D26, OpenMP niti):** nove sesije finalne verzije (OpenMP) i nove runde nivoa, uz Naivnu M3 i M3 +
auto-vektorizaciju u istoj sesiji. Sesije od 2026-11-30 (`std::thread`) ostaju u izvještaju s datumom u nazivu. Prije komande:
`PROF=Solver/build/smoke_prof.exe BENCH=Solver/build/smoke_bench.exe VERSION=d19 THREADS=6 GRIDS="64 96 128" STAGES=all
EXTRA="--warm --iters 6 --solver rbgs --omega 1.5 --block" perf/uprof/collect.sh omp_tbp tbp 20` (i `omp_ebp assess_ext 20`).

```
python tools/uprof_report.py perf/uprof/2026-12-06_omp_tbp perf/uprof/2026-12-06_omp_ebp --reuse perf/uprof/report_v2.html   --levels perf/rounds/2026-12-06_omp -o perf/uprof/report_v2.html
```

Izvještaj od 2026-11-15 se pravi iz svih 15 foldera: šest `2026-11-15_ver_*` i devet starijih iz komande gore.

- `collect.sh` za svaku sesiju pokreće `smoke_prof` pod uProf-om (`--start-delay` preskače 100 koraka razvoja
  strujanja), pa pravi `report.csv` (tabela funkcija) i `detail.csv` (uzorci po instrukciji). U
  `session_info.txt` upisuje ispis `smoke_bench --hwinfo`, module RAM-a i verziju profilera.
- `tools/uprof_report.py` (samo standardna biblioteka Pythona) čita te CSV fajlove i pravi **jedan samostalan
  HTML**. Funkcije su fazama pridružene po imenu (tabela `PHASES` u skripti). Kolone metrika čita po imenu, pa
  iste funkcije obrađuju TBP i sesije s brojačima.
- **Izgled izvještaja (od 2026-11-13, po uzoru na Intel VTune).** Sesije istog posla snimljene različitim
  konfiguracijama (folderi koji se razlikuju samo po završetku `_tbp`, `_ebp`, `_inst`) spajaju se u jedno
  **mjerenje**, koje se bira u listi na vrhu. Kartice:

  | Kartica | Šta pokazuje | VTune prikaz kojem odgovara |
  | :--- | :--- | :--- |
  | Sažetak | CPU vrijeme, CPI, pogrešna grananja, L1 promašaji, punjenja iz RAM-a za cijelu sesiju; najvrelije funkcije; udio faza | Summary |
  | Hotspots | mapa faza → funkcija i tabela funkcija s trakama; grupisanje po fazi ili modulu; osnova je vrijeme ili ciklusi | Hotspots (Bottom-up) |
  | Mikroarhitektura | po funkciji: CPI, grananja, pogrešna predviđanja, L1 promašaji, čitanja preko linije keša, STLI, i frontend (op cache, keš instrukcija, ITLB) iz `inst_access` | Microarchitecture Exploration |
  | Keš i memorija | veličina polja prema L1 / L2 / L3; po funkciji: L1 promašaji, punjenja L1 iz L2 / L3 / RAM-a i udio funkcije u svim punjenjima | Memory Access |
  | Instrukcije | instrukcije funkcije po adresi, toplotna skala po udjelu ili po izabranom brojaču, oznake petlji i preskočenih dijelova | Assembly |
  | Ocjena (od 2026-11-15) | jedna verzija na jednoj mreži, jednostavnim jezikom: brzina, niti, SIMD, količina posla, CPI, keš, grananja, faze; uz svaku stavku odnos prema naivnoj verziji | nema |
  | Poređenje verzija (od 2026-11-15) | dvije verzije koda na istoj mreži (zadano naivna prema finalnoj): ms po koraku i S po fazi, instrukcije, CPI, brojači po koraku, širina instrukcija, najvrelije funkcije, službeni S iz `perf/results.csv` | Compare |
  | Sve sesije, O mjerenju | popis sesija, značenje kolona, hardver, tabela "šta od VTune-a imamo, a šta ne" | |

  Boje ćelija su relativne (najveća vrijednost u koloni je najtamnija); pragova "dobro / loše" nema jer ih nismo
  mjerili. Vrijednosti za cijelu sesiju ili fazu se računaju iz tabele funkcija: omjer svake funkcije se ponderiše
  svojim nazivnikom (PTI brojem instrukcija, postotak pogrešnih grananja brojem grananja, L1 promašaji brojem
  pristupa memoriji). Stanje prikaza je u adresi (npr. `report.html#w=1&tab=cache`), pa se prikaz može poslati.
- **Šta izvještaj nema, jer podataka nema** (isto piše u kartici "O mjerenju"): stablo poziva i flame graph
  (`Call Stack Sampling: False`), VTune-ovu podjelu ciklusa na Front-End / Bad Speculation / Back-End / Retiring
  (nema brojača mikro operacija), prikaz po objektima memorije (nema IBS-a ni L3 brojača), linije izvornog koda
  (izvještaji su pravljeni s `--disasm-only`) i vremensku osu. Stablo poziva i linije koda bi tražili novo
  skupljanje, odnosno novi izvoz iz uProf-a; nije urađeno.
- Sirovi fajlovi uProf-a (`.prd`, `.db`) se ne commituju (`.gitignore`); CSV, `workload.txt` i HTML da.

**Oprez pri čitanju instrukcija ("skid").** Uzorak se često pripiše instrukciji *poslije* one koja je stvarno
spora. Visok postotak na jednoj instrukciji znači "ovdje ili neposredno prije". TBP ne kaže *zašto* je mjesto sporo.

---

## 4. Nalazi i hipoteze (2026-11-11)

Sesije: `perf/uprof/2026-11-11_tbp/` (vremensko uzorkovanje, oko 19 000 do 29 000 uzoraka svaka),
`perf/uprof/2026-11-11_ebp/` (brojači, `assess_ext`) i `perf/uprof/2026-11-11_inst/` (brojači, `inst_access`).
Sve su iz profilne gradnje, 20 s po sesiji (`inst`: 10 s). Vremena iz `smoke_prof` su iz profilne gradnje pod
profilerom; služe za odnose unutar tabela, ne za S. Odjeljci 4.1 i 4.2 su iz TBP sesija, 4.5 do 4.7 iz brojača.

### 4.1 Gdje ide vrijeme cijelog koraka (`--stage all`)

| Faza | 64³ | 128³ |
| :--- | ---: | ---: |
| Jacobi (`jacobiSlabAvx2`) | 35.2% | 49.4% |
| Advekcija (`advectRow3` + `advectRow2`) | 43.4% | 27.0% |
| Sile (vorticity confinement, uzgon) | 8.7% | 9.8% |
| Rubni uslovi (`setBoundary`) | 7.5% | 8.5% |
| Projekcija bez Jacobija (divergencija, gradijent) | 4.1% | 4.6% |
| Kopiranje i punjenje (`fill`, `clear`) | 1.0% | 0.7% |

Sesije s brojačima daju istu sliku, ovaj put kao udio ciklusa: na 64³ Jacobi 35.3%, advekcija 42.4%, sile 8.5%,
`setBoundary` 7.9%; na 128³ Jacobi 52.5%, advekcija 23.7%, sile 9.9%, `setBoundary` 8.4%. Dva nezavisna načina
mjerenja se slažu na nekoliko procentnih poena.

### 4.2 Vrijeme po ćeliji (iz `workload.txt`)

| Posao | 64³ | 128³ | 128³ / 64³ |
| :--- | ---: | ---: | ---: |
| Jacobi iteracija (sa `setBoundary`) | 0.285 ns po ćeliji | 0.579 ns | 2.03x |
| Advekcija (5 polja) | 13.5 ns po ćeliji | 12.0 ns | 0.89x |
| Sile (uključuje `memcpy` brzine) | 4.20 ns po ćeliji | 5.75 ns | 1.37x |

Da jezgro ne zavisi od veličine podataka, vrijeme po ćeliji bi bilo isto. Jacobi je na 128³ dvostruko sporiji po
ćeliji, advekcija nije sporija.

### 4.3 Hipoteze

| ID | Hipoteza | Odgovor | Dokaz |
| :--- | :--- | :--- | :--- |
| H1 | Jacobi na 128³ je ograničen memorijom | **Podržana**, s tri nezavisna dokaza. Direktan broj L3 promašaja nije dostupan (nema `L3 PMC`). | Vrijeme po ćeliji je 2.03x veće nego na 64³ (4.2); E ≈ 0.94 (2.3); tri polja imaju 26.3 MiB prema 16 MiB L3 (odjeljak 1). Brojači (4.5): iste instrukcije, CPI 0.54 na 64³ prema 1.45 na 128³, grananja ne griješe, a punjenja L1 iz RAM-a rastu s 0.00 na 1.50 PTI. |
| H2 | Jacobi na 64³ je ograničen dijeljenjem (`vdivps`) | **Nije dokazano ni oboreno.** | Na 64³ 53 do 55% uzoraka sesije pada na upis `vmovups` odmah iza `vdivps` (TBP i brojači isto), a samo 4 do 5% na `vdivps`. Zbog skida to odgovara H2, ali isto bi izgledalo da je spor sam upis. `assess_ext` nema brojač zauzetosti djelitelja, a pojavilo se i drugo objašnjenje: taj upis svaki drugi put prelazi granicu linije keša (4.6). Dodatni znak opreza: na tu istu instrukciju pada i 54% uzoraka brojača *izvršenih instrukcija*, iako se svaka od 12 instrukcija petlje izvrši jednako često. Dakle raspodjela po instrukcijama u ovoj petlji je posljedica načina uzorkovanja, ne mjera troška. Razdvojio bi ih eksperiment (kandidati 2 i 4 dolje) ili IBS. |
| H3 | Advekcija troši vrijeme na oponašani gather | **Djelimično.** | U sesijama `advect` (64³ / 128³): slaganje vektora iz pojedinačnih vrijednosti (`vinsertps`, `vmovlhps`, `vextract...`) 25.9% / 27.1%, pojedinačna čitanja `vmovss` 10.0% / 10.4%; zajedno oko 36%. Najveća vrsta je ipak račun u registrima (težine i interpolacija) 41.6% / 40.8%. Još 14 do 15% su čitanja iz memorije, među njima i vraćanje vrijednosti sa steka (`mov 0x270(%rbp)`): kompajleru ponestaje registara. Advekcija nije ograničena memorijom (4.2); brojači to potvrđuju: CPI je isti na 64³ i 128³ (0.38 do 0.44) i gotovo nema punjenja L1 izvan L2 (4.5). |
| H4 | Grananja u vrućim jezgrima rijetko griješe | **Podržana.** | Brojači (4.5): pogrešno je predviđeno 0.07 do 0.59% grananja u Jacobiju, `setBoundary` i silama, a 0.9 do 1.25% u advekciji, gdje grananja gotovo i nema (2 do 4 na 1000 instrukcija). Prag za "rijetko" nismo zadavali; ovo su izmjereni brojevi. |
| H5 | Frontend zastoja nema | **Podržana u okviru onoga što je mjereno.** | Brojači `inst_access` (4.7): promašaji keša instrukcija ispod 1.2 na 1000 instrukcija, promašaji ITLB-a praktično 0, op cache promašuje 1 do 2.4% pristupa u Jacobiju, silama i `setBoundary`. Izuzetak je advekcija (3.6 do 12.6%), ali ona ima najniži CPI. Zastoji pri otpremanju µop-ova nisu mjereni. |

### 4.4 Nalaz koji nije bio među hipotezama: `setBoundary`

`setBoundary` je **7.5% (64³) i 8.5% (128³) cijelog koraka**, i oko 9 do 10% sesije `jacobi`, jer se poziva
poslije svake Jacobi iteracije (40 puta po koraku). Najviše uzoraka je u skalarnoj petlji s `mulss` (množenje
predznakom, po jedna vrijednost). Za pritisak je predznak uvijek +1, pa je to množenje jedinicom.

### 4.5 Šta kažu hardverski brojači (`assess_ext`)

**Kako čitati kolone.** Brojač je registar u procesoru koji broji jedan događaj (ciklus, izvršenu instrukciju,
promašaj keša). uProf uzme uzorak svaki put kad brojač odbroji zadani broj događaja, pa iz omjera uzoraka računa:

- **CPI** (ciklusa po instrukciji): manje je bolje. Ista funkcija s istim instrukcijama i većim CPI-jem znači da
  procesor na nešto **čeka**.
- **PTI**: događaja na 1000 izvršenih instrukcija.
- **Punjenje L1 ("demand refill")**: instrukcija je tražila podatak kojeg nema u L1, pa je linija keša donesena
  iz L2, iz L3 ili iz RAM-a. Broje se samo punjenja na koja je instrukcija čekala. Linije koje je **prefetcher**
  (dio procesora koji prepozna pravilan hod kroz memoriju i unaprijed donosi sljedeće linije) donio na vrijeme
  ovdje se ne vide.
- Apsolutni brojevi uzoraka nisu preračunati u cikluse (19 događaja dijeli 6 brojača); koristimo samo omjere.

Vrijednosti su iz sesija jedne faze (`jacobi`, `advect`, `forces`), 64³ / 128³:

| Funkcija | CPI | Grananja (PTI) | Pogrešno predviđena | Punjenja L1 iz L2 (PTI) | iz L3 (PTI) | iz RAM-a (PTI) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `jacobiSlabAvx2` | 0.54 / 1.45 | 85.8 / 84.8 | 0.18% / 0.12% | 39.3 / 36.2 | 1.47 / 0.84 | 0.00 / 1.50 |
| `setBoundary` (u sesiji `jacobi`) | 0.51 / 2.17 | 108 / 105 | 0.15% / 0.59% | 23.2 / 20.5 | 133 / 42.9 | 0.00 / 52.7 |
| `advectRow3` | 0.38 / 0.38 | 2.8 / 2.3 | 1.25% / 1.18% | 2.8 / 6.1 | 0.11 / 0.04 | 0.03 / 0.05 |
| `advectRow2` | 0.44 / 0.40 | 3.9 / 3.1 | 1.01% / 0.89% | 6.0 / 7.7 | 0.07 / 0.05 | 0.08 / 0.04 |
| `vorticityRow` | 0.67 / 1.62 | 38.1 / 34.4 | 0.22% / 0.20% | 91.6 / 26.0 | 1.32 / 0.64 | 0.79 / 1.13 |
| `confinementRow` | 0.47 / 1.08 | 29.1 / 25.7 | 0.20% / 0.23% | 4.2 / 4.9 | 0.16 / 0.13 | 0.01 / 0.36 |
| `applyBuoyancy` | 0.48 / 0.70 | 86.8 / 82.6 | 0.09% / 0.07% | 1.8 / 4.3 | 0.07 / 0.16 | 0.26 / 0.67 |

Šta se iz ovoga vidi:

- **Jacobi.** Na 128³ izvršava iste instrukcije kao na 64³ (isti broj grananja i pristupa memoriji na 1000
  instrukcija), ali mu za svaku treba 2.7 puta više ciklusa (CPI 0.54 prema 1.45). Grananja ne griješe ni tu ni
  tamo. Jedini brojač koji se mijenja je punjenje iz RAM-a: 0.00 prema 1.50 PTI. Taj broj je mali jer prefetcher
  donosi većinu linija, ali ih na 128³ ne donosi dovoljno brzo: jezgro čeka memoriju.
- **`setBoundary`.** Ovo je najjasniji slučaj. Petlja po plohama `x = 0` i `x = nx+1` u svakom koraku skače na
  drugi red polja, pa prefetcher ne pomaže. Na 64³ gotovo svaki takav pristup puni L1 iz L3 (133 PTI). Na 128³
  polje ne staje u L3, pa punjenja dolaze iz RAM-a (52.7 PTI), a CPI raste s 0.51 na 2.17.
- **Advekcija.** CPI je isti na obje mreže (0.38 do 0.44) i gotovo nema punjenja izvan L2. Advekcija nije
  ograničena memorijom; ograničava je količina računa.
- **Sile.** `vorticityRow` i `confinementRow` na 128³ imaju 2.3 do 2.4 puta veći CPI, slično Jacobiju.
- **Miješanje SSE i AVX koda** (`SSE_AVX_STALLS`) je 0 u svim funkcijama solvera.

**Red koji izgleda pogrešno.** U sesijama `forces` jedan red iz `ucrtbase.dll` ima CPI u hiljadama. To je
`memcpy` kojim `smoke_prof` vraća brzinu prije svakog poziva: jedna instrukcija `rep movsb` kopira cijelo polje,
pa na mnogo ciklusa dolazi vrlo malo izvršenih instrukcija i omjeri gube smisao. Taj red nije dio solvera.

### 4.6 Novi nalaz: čitanja i upisi preko granice linije keša

Kolona `MISALIGNED_LOADS` broji čitanja koja prelaze granicu linije keša (64 B) ili stranice. Na 1000 instrukcija
(64³ / 128³): `jacobiSlabAvx2` 342 / 413, `vorticityRow` 264 / 240, `confinementRow` 158 / 151, `applyBuoyancy`
95 / 170, advekcija 7 do 27.

**Odakle dolazi.** `Field3D` poravnava početak svakog reda na 32 B (red je zaokružen na 8 floatova, cijeli niz
na 64 B). Ali prva unutrašnja ćelija je `i = 1`, dakle 4 B iza početka reda (ćelija `i = 0` je ghost). AVX2
petlja zato čita i piše blokove od 32 B koji počinju na pomaku 4 B: svaki drugi takav blok prelazi granicu
linije od 64 B. U Jacobiju to vrijedi za četiri susjeda (`j±1`, `k±1`), divergenciju i upis; `i+1` je na pomaku
8 B, a jedino je `i−1` poravnat. Po kodu se očekuje oko 3 takva čitanja po prolazu petlje od 12 instrukcija,
dakle oko 250 PTI; izmjereno je 342 do 413. Red veličine se slaže, razlika nije objašnjena.

**Šta nije poznato.** Koliko ciklusa to košta **nije izmjereno**. Tehnika T11 (poravnanje) u PERF_LOG-u je
zabilježena kao "raspored postoji, učinak nije mjeren". Ovo je prvi dokaz da poravnanje reda ne znači poravnanje
onoga što petlja stvarno čita.

Kolona `STLI_OTHER` (čitanje koje mora čekati raniji upis na adresu koja se djelimično preklapa) je povišena u
`vorticityRow` (31 / 121 PTI) i `subtractPressureGradient` (117 PTI na 128³). Uzrok u kodu nije istražen.

### 4.7 Frontend (`inst_access`)

**Šta je frontend.** Procesor radi u dva dijela. *Frontend* donosi instrukcije iz memorije i dekodira ih u mikro
operacije (µop); *backend* ih izvršava. Dekodirane µop-ove procesor čuva u posebnom kešu ("op cache"), pa vruću
petlju ne mora ponovo dekodirati. Ako frontend ne stiže isporučiti µop-ove (promašaj keša instrukcija, promašaj
op cachea, promašaj ITLB-a, tj. keša prevođenja adresa stranica s kodom), backend stoji bez posla.

Konfiguracija `inst_access`, sesije jedne faze, 64³ / 128³:

| Funkcija | Promašaji op cachea (udio pristupa) | Promašaji L1 keša instrukcija (PTI) | Promašaji ITLB-a (PTI) |
| :--- | ---: | ---: | ---: |
| `jacobiSlabAvx2` | 1.3% / 1.4% | 0.42 / 0.48 | 0.00 / 0.00 |
| `setBoundary` (u sesiji `jacobi`) | 1.9% / 1.0% | 1.16 / 0.60 | 0.00 / 0.00 |
| `advectRow3` | 4.1% / 3.6% | 0.60 / 0.60 | 0.00 / 0.00 |
| `advectRow2` | 12.6% / 5.6% | 0.58 / 0.51 | 0.00 / 0.00 |
| `vorticityRow` | 1.7% / 2.4% | 0.45 / 0.57 | 0.00 / 0.01 |
| `confinementRow` | 1.3% / 1.9% | 0.29 / 0.40 | 0.00 / 0.00 |

- U Jacobiju, silama i `setBoundary` frontend gotovo nikad ne promašuje: vruće petlje su kratke i ostaju u op cacheu.
- Advekcija ima veće petlje (jedan prolaz obrađuje do tri polja), pa op cache promašuje češće, naročito
  `advectRow2` (5.6 do 12.6%). Njen CPI je ipak najniži u solveru (0.38 do 0.44), pa to nije vidljivo usko grlo.
- CPI iz ovih sesija se slaže s onim iz `assess_ext` (Jacobi 0.53 / 1.37 prema 0.54 / 1.45), iako su to zasebna
  pokretanja s drugim skupom brojača.
- **Kolona koju ne koristimo.** `L2_CACHE_MISSES_FROM_IC_MISSES` daje 5 do 27 PTI za Jacobi i `setBoundary`,
  više nego što uopšte ima promašaja keša instrukcija (ispod 1.2 PTI), i raste tamo gdje rastu promašaji
  *podataka*. Te dvije kolone se ne slažu, pa iz nje ne izvodimo ništa. Uzrok nije utvrđen.
- **Granica mjerenja.** Ovi brojači pokrivaju keš instrukcija, op cache i ITLB. Brojača za zastoje pri
  otpremanju µop-ova u ovim konfiguracijama nema, pa "frontend zastoja nema" nije dokazano u punom smislu.

---

## 5. Kandidati za optimizaciju, poredani po dokazu

Ništa od ovoga **nije implementirano**. Svaka izmjena ide po protokolu iz OPTIMIZATION.md (hipoteza, tačnost,
mjerenje po D10, unos u PERF_LOG.md).

**Tačka G0 (2026-11-11, Ermin): zasad se ništa od ovoga ne radi.** Rad se nastavlja na M-VIZ (vizualizacija).
Tabela ostaje kao spisak kandidata za kasnije.

| # | Kandidat | Dokaz | Očekivani domet | Mijenja rezultat? |
| ---: | :--- | :--- | :--- | :--- |
| 1 | `setBoundary`: bez množenja za skalarna polja, petlje po plohama koje se vektoriziraju (nivo 1: T10, T12) | 7.5 do 8.5% cijelog koraka, skalarni `mulss` (4.4). Brojači: plohe `x` pune L1 iz L3 (64³) odnosno iz RAM-a (128³), CPI na 128³ je 2.17 (4.5) | najviše taj udio; koliko stvarno, nije izmjereno. Dio troška je čekanje na memoriju, a njega uklanjanje množenja ne dira | ne mora (kopija umjesto množenja s 1 je bit po bit ista) |
| 2 | Poravnanje onoga što petlje stvarno čitaju (nivo 1: T11): pomjeriti raspored tako da `i = 1` padne na granicu od 32 B | 342 do 413 čitanja preko granice linije na 1000 instrukcija u Jacobiju, 150 do 260 u silama (4.6) | **nije izmjereno**; trošak jednog takvog čitanja na Zen 3 ne znamo. Mijenja `Field3D`, pa dira sve faze i `DensityView` | ne (isti račun, drugi raspored u memoriji) |
| 3 | Jacobi na 128³: manje prometa memorije (npr. upis bez "write allocate", nivo 2: fino podešavanje memorije) | E ≈ 0.94, 2.03x po ćeliji, CPI 2.7x veći nego na 64³ (H1) | nije izmjereno; na mrežama koje staju u keš može biti sporije, pa bi išlo samo za velike mreže | ne |
| 4 | Jacobi: množenje s 1/6 umjesto `vdivps` | H2 nije razdvojena; eksperiment bi je razdvojio | nije izmjereno | **da** (drugačije zaokruživanje; D11 to isključuje dok tim ne odluči) |
| 5 | Advekcija: pravi `vgatherdps` ili manje pritiska na registre | oko 36% uzoraka advekcije u slaganju vektora i pojedinačnim čitanjima (H3); CPI 0.38 do 0.44, dakle procesor ne čeka, nego ima mnogo instrukcija | nije izmjereno; M4-014 bilježi da ručni gather na Zen 3 nije provjeren | ne |
| 6 | Sile na 128³ | 1.37x po ćeliji prema 64³ (uključuje `memcpy` iz `smoke_prof`); CPI `vorticityRow` i `confinementRow` 2.3 do 2.4x veći nego na 64³ | srednji dokaz da su na 128³ ograničene memorijom; šta uraditi, nije razrađeno | ne |

**Šta još nedostaje.** H2 nije razdvojena (treba eksperiment ili IBS). Trošak čitanja preko granice linije nije
izmjeren. Nijedan kandidat nema izmjereno ubrzanje: to se mjeri tek kad se izmjena napravi, po protokolu D10.

---

## 6. Profil s preprekama (2026-11-12, P5)

Isti postupak kao u odjeljku 3, ali cijeli korak (`--stage all`) s preprekom u kutiji. Pitanje: **gdje u koraku
ide vrijeme koje prepreke dodaju, i mijenjaju li prepreke ponašanje ostalih jezgara?** Koliko je korak sporiji
mjeri se drugačije (protokol D10) i piše u [PERF_LOG.md](PERF_LOG.md), odjeljak 9.

### 6.1 Kako je mjereno

- `smoke_prof --obstacle sphere|blanket` (samo uz `--stage all`). Cijeli korak u `smoke_prof` zove iste funkcije
  istim redom kao `SmokeSolver::step`, uključujući pozive za prepreke. Scenariji su isti kao u
  `smoke_bench --obstacle` (zajednički header `Solver/apps/common/ObstacleScenarios.h`): kugla poluprečnika 0.15
  kutije u sredini, odnosno porozni sloj debeo dvije ćelije na visini 0.45 sa σ = 20 1/s.
- Šest sesija, sve istog dana i iz iste profilne gradnje, 20 s svaka, 64³ i 128³:

```
OBSTACLE=none    STAGES=all perf/uprof/collect.sh obs_none_tbp    tbp        20
OBSTACLE=sphere  STAGES=all perf/uprof/collect.sh obs_sphere_tbp  tbp        20
OBSTACLE=blanket STAGES=all perf/uprof/collect.sh obs_blanket_tbp tbp        20
(isto s "assess_ext" umjesto "tbp" i oznakom *_ebp)
```

- Sesija bez prepreke je ponovljena istog dana da poređenje ne zavisi od stanja računara 2026-11-11.
- Provjera prije mjerenja: profilna i obična gradnja daju `--verify` bit po bit isto; 58/58 testova.
- U `tools/uprof_report.py` dodana je faza **Prepreke** (funkcije iz `Solver/src/stages/Obstacles.cpp`).
  Svih 36 sesija je u `perf/uprof/report.html`.

### 6.2 Udio faza u cijelom koraku (vremensko uzorkovanje)

| Faza | 64³ bez | 64³ kugla | 64³ deka | 128³ bez | 128³ kugla | 128³ deka |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| Jacobi | 34.8% | 35.2% | 35.4% | 51.9% | 51.9% | 51.2% |
| Advekcija | 42.9% | 39.4% | 42.0% | 24.1% | 23.7% | 25.6% |
| Sile | 9.1% | 8.8% | 9.1% | 9.2% | 9.1% | 9.8% |
| Rubni uslovi (`setBoundary`) | 7.7% | 8.9% | 7.9% | 9.8% | 8.0% | 8.2% |
| Projekcija bez Jacobija | 4.3% | 4.5% | 4.4% | 4.3% | 4.1% | 4.4% |
| **Prepreke** | 0 | **2.2%** | **0.1%** | 0 | **2.5%** | **0.1%** |
| Kopiranje i punjenje | 1.0% | 0.9% | 1.0% | 0.7% | 0.6% | 0.7% |

Sesija bez prepreke daje istu sliku kao 2026-11-11 (odjeljak 4.1: 64³ Jacobi 35.2%, advekcija 43.4%; 128³ Jacobi
49.4%, advekcija 27.0%), na dva do tri procentna poena.

### 6.3 Prepreke po funkcijama (kugla, udio cijelog koraka)

| Funkcija | Šta radi | Koliko puta po koraku | 64³ | 128³ |
| :--- | :--- | :--- | ---: | ---: |
| `extendIntoSolids` | granična čvrsta ćelija = srednja vrijednost fluidnih susjeda (pritisak, gustina, temperatura) | 42 (40 puta za pritisak, poslije svake Jacobi iteracije; 2 puta prije advekcije skalara) | 1.37% | 1.73% |
| `reflectVelocityIntoSolids` | brzina u čvrstim ćelijama: nula, pa odbijanje na površini | 3 (poslije sila, advekcije brzine i projekcije) | 0.71% | 0.63% |
| `clearSolidScalars` | dim i temperatura u čvrstim ćelijama na 0 | 2 | 0.14% | 0.12% |

Kod deke gotovo sve otpada na `applyPorousDrag` (0.07% koraka na obje mreže).

**Najveći dio troška prepreka je prenos pritiska poslije svake Jacobi iteracije.** To se slaže s mjerenjem po
D10: tamo je jedina faza s presudom "sporije" (osim izvora) bila Jacobi iteracija s kuglom na 64³, 3.75% sporija;
ovdje je `extendIntoSolids` 1.37% koraka, što je 3.9% vremena Jacobija (1.37 / 35.2). Dva nezavisna mjerenja daju
isti red veličine.

### 6.4 Brojači za funkcije prepreka (`assess_ext`, kugla, 64³ / 128³)

| Funkcija | CPI | Grananja (PTI) | Pogrešno predviđena | Punjenja L1 iz L2 (PTI) | iz L3 (PTI) | iz RAM-a (PTI) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `extendIntoSolids` | 0.45 / 1.81 | 128 / 143 | 1.36% / 2.86% | 6.7 / 6.1 | 19.4 / 9.8 | 1.0 / 11.7 |
| `reflectVelocityIntoSolids` | 0.55 / 1.42 | 169 / 184 | 0.82% / 0.75% | 18.3 / 11.1 | 15.5 / 8.7 | 2.1 / 8.5 |
| `clearSolidScalars` | 0.60 / 1.31 | 183 / 223 | 0.00% / 0.33% | 12.5 / 13.1 | 34.2 / 2.2 | 9.2 / 10.9 |
| `jacobiSlabAvx2` (poređenje) | 0.57 / 1.52 | 86 / 85 | 0.16% / 0.13% | 26.7 / 35.1 | 1.1 / 0.9 | 0.02 / 1.84 |

Šta se vidi:

- **Petlje po listama su kod s mnogo grananja** (128 do 223 grananja na 1000 instrukcija; Jacobi 85). Razlog je
  unutrašnja petlja po susjedima, koja ima 1 do 3 prolaza po ćeliji. Zato `extendIntoSolids` pogrešno predvidi
  1.4 do 2.9% grananja, deset do dvadeset puta češće nego Jacobi.
- **Na 128³ i ove petlje čekaju memoriju.** CPI raste tri do četiri puta (0.45 na 1.81), a punjenja L1 iz RAM-a
  s 1.0 na 11.7 PTI. Lista skače po mreži (ćelije površine kugle nisu susjedne u memoriji), pa prefetcher ne
  pomaže, isto kao kod ploha `x` u `setBoundary` (odjeljak 4.5).
- Uzoraka je malo (`clearSolidScalars`: 72 i 180 uzoraka ciklusa; `extendIntoSolids`: 697 i 2034), pa su brojevi
  za male funkcije grubi.

### 6.5 Mijenjaju li prepreke ostala jezgra?

Ne, u okviru onoga što brojači pokazuju. CPI glavnih jezgara, 64³ / 128³:

| Funkcija | Bez prepreke | Kugla | Deka |
| :--- | ---: | ---: | ---: |
| `jacobiSlabAvx2` | 0.56 / 1.57 | 0.57 / 1.52 | 0.57 / 1.49 |
| `advectRow3` | 0.38 / 0.38 | 0.38 / 0.40 | 0.38 / 0.39 |
| `advectRow2` | 0.45 / 0.42 | 0.46 / 0.42 | 0.45 / 0.43 |
| `setBoundary` | 0.81 / 2.51 | 0.77 / 2.45 | 0.81 / 2.46 |

Razlike su u drugoj decimali. To je ono što D16 tvrdi: vektorizirana jezgra ne znaju za prepreke i rade isto.

`setBoundary` u sesijama cijelog koraka ima CPI 0.8 (64³), više nego 0.51 u sesiji `jacobi` iz odjeljka 4.5, jer
ovdje radi i nad brzinom, gustinom i temperaturom, a ne samo nad pritiskom.

### 6.6 Zaključak i kandidati

- Prepreke dodaju novu fazu od oko **2.2 do 2.5% koraka za kuglu** i **0.1% za deku**. Ostale faze se ne mijenjaju.
- Od toga je oko 60% `extendIntoSolids`, i to gotovo sve za pritisak, jer se za njega zove 40 puta po koraku.
- Udjeli su iz uzoraka, ne iz mjerenja vremena: ne smiju se čitati kao "korak je 2.2% sporiji" (za to vrijedi
  PERF_LOG.md, odjeljak 9, gdje je trošak cijelog koraka ispod šuma).
- **Kandidat za kasnije (nije implementiran, nije odobren):** petlja po susjedima u `extendIntoSolids` bez
  unutrašnje petlje promjenljive dužine (npr. fiksno 6 mjesta s težinom 0 za susjede koji nisu fluid), da nestanu
  pogrešna grananja. Dokaz: 1.4 do 2.9% pogrešnih grananja. Očekivani domet: najviše dio od 1.4 do 1.7% koraka;
  **nije izmjereno**. Mijenja li rezultat: zavisi od redoslijeda sabiranja, pa bi tražio provjeru hash-a s
  preprekama. Ide u tabelu iz odjeljka 5 kao kandidat 7, s najmanjim očekivanim dobitkom od svih.
- **Nije mjereno:** veće prepreke, prepreke uz zid kutije (tada se poslije njih osvježava i ghost sloj),
  `inst_access` (frontend) s preprekama.

---

## 7. Poređenje verzija: naivna, auto-vektorizirana i finalna (2026-11-15)

Pitanje: **šta se u procesoru promijenilo između naivne i optimizirane verzije**, ne samo koliko je brže. Ranije
"Poređenje" u izvještaju je poredilo mreže (64³ prema 128³), što nije poređenje verzija; od 2026-11-15 poredi
verzije koda na istoj mreži.

### 7.1 Kako je mjereno

- Tri verzije istog posla (`smoke_prof --stage all --version ...`, odjeljak 3.2): **m3** (naivna: M3 kod bez
  vektorizacije), **m3auto** (M3 kod sa zadanim opcijama) i **m4** (finalna). Mreže 64³ i 128³.
- Svaka kombinacija snimljena dvaput: `tbp` i `assess_ext`, po 20 s. Ukupno 12 sesija, folderi
  `perf/uprof/2026-11-15_ver_<verzija>_tbp` i `_ebp`. Isti dan, isti računar (PC-2), profilna gradnja.
- Računar **nije bio posebno umiren** (u upotrebi tokom snimanja). Ovo nije mjerenje po protokolu D10; službena
  ubrzanja ostaju ona iz PERF_LOG.md, odjeljak 7.
- Provjera prije snimanja: obična gradnja, 65/65 testova i `smoke_bench --verify` bit po bit isto.

### 7.2 Vrijeme koraka i ubrzanje

| Mreža | Naivna (m3) | Auto (m3auto) | Finalna (m4) | S m3 / m4 (profil) | S službeno (PERF_LOG 7) |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 64³ | 24.22 ms | 18.91 ms | 8.73 ms | 2.77x | 3.22x |
| 128³ | 205.22 ms | 168.81 ms | 101.44 ms | 2.02x | 2.23x |

Vremena su iz `tbp` sesija (profilna gradnja pod profilerom). Odnos je manji od službenog; uzrok nije utvrđen
(druga gradnja, profiler, računar u upotrebi). Za izvještaj se koristi službeni S.

### 7.3 Šta se promijenilo u procesoru (m3 prema m4)

| Veličina | 64³: m3 | 64³: m4 | 128³: m3 | 128³: m4 |
| :--- | ---: | ---: | ---: | ---: |
| CPI | 0.34 | 0.56 | 0.38 | 0.92 |
| Udio vremena u instrukcijama s `ymm` registrima (8 floatova) | 0.0% | 50.8% | 0.0% | 54.9% |
| Udio vremena u skalarnim float instrukcijama | 80.9% | 10.5% | 81.9% | 8.0% |
| L1 promašaji (% pristupa memoriji) | 4.4% | 12.9% | 4.1% | 14.5% |
| Punjenja L1 iz RAM-a (PTI) | 0.18 | 1.19 | 0.87 | 2.84 |
| Pogrešno predviđena grananja | 0.20% | 0.26% | 0.59% | 0.19% |

- **Finalna verzija izvršava oko 4 puta manje instrukcija po koraku, a svaka traje duže.** CPI raste 1.62 puta
  na 64³ i 2.43 puta na 128³. Ubrzanje je količnik ta dva efekta.
- **Broj instrukcija nije izbrojan direktno.** Odnos je procijenjen na dva načina: iz vremena koraka i CPI-ja
  (4.07 na 64³, 4.77 na 128³) i iz broja uzoraka brojača instrukcija po koraku (3.77 i 3.67). Razlika je do 30%
  i **nije objašnjena**; izvještaj zato prikazuje raspon. Sesije s brojačima usporavaju program različito po
  verziji (m3 1.26 do 1.31 puta, m4 1.35 do 1.40 puta prema `tbp`), što je mogući uzrok, ali nije provjereno.
- **Stope na 1000 instrukcija nisu uporedive među verzijama**, jer verzije izvršavaju različit broj instrukcija.
  Preračunato po koraku (procjena iz vremena i CPI-ja), finalna verzija ima približno isto L1 promašaja kao
  naivna (1.08 puta na 64³, 1.07 puta na 128³): podataka koje korak mora proći ima isto, a instrukcija je manje,
  pa na svaku dolazi više čekanja. To se slaže s H1 (odjeljak 4.3).
- **Faze** (64³, ms po koraku, m3 → m4): Jacobi 10.53 → 3.00, advekcija 9.79 → 3.65, sile 2.29 → 0.81, rubni
  uslovi 0.86 → 0.79. `setBoundary` se gotovo nije ubrzao, pa mu je udio porastao s 3.6% na 9.1% (kandidat 1 iz
  odjeljka 5).
- **Širina instrukcija** je određena po registrima i imenu instrukcije u ispisu uProf-a (`width_index` u
  `tools/uprof_report.py`), a udio po uzorcima vremena. Zbog skida je približna.

### 7.4 Kartica "Ocjena"

Opisuje jednu verziju na jednoj mreži jezikom za čitaoca bez tehničkog znanja. **Nema ocjena ni pragova**
("dobro", "loše", 1 do 5), jer takve granice nismo mjerili: svaka stavka je izmjeren broj ili odnos prema naivnoj
verziji. Paralelizam je podijeljen na dvoje: niti (program koristi 1 od 12; odluka D8) i SIMD unutar niti (udio
vremena u instrukcijama od 8 floatova). Rečenica o tome da dodatne niti na 128³ možda neće dati srazmjerno
ubrzanje u Jacobiju je pretpostavka iz H1 i označena je kao **nije izmjereno**.

### 7.5 Šta nije urađeno

- `inst_access` (frontend) za verzije m3 i m3auto.
- Pojedinačne faze (`--stage jacobi|advect|forces`) za M3 kod: M3 korak je jedna funkcija za cijeli korak.
- Ponavljanje na umirenom računaru i više sesija po verziji (raspon nije poznat).
