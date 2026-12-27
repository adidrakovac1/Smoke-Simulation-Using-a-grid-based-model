# PERF_LOG: evidencija optimizacija i mjerenja

Pravila vođenja su u [OPTIMIZATION.md](OPTIMIZATION.md). Ukratko: **jedan unos po izmjeni, i
kad ne pomaže**; mjerenje u istoj sesiji sa osnovom; glavne metrike su ubrzanje **S** i delta **Δ**.
Strojno čitljiva kopija je `perf/results.csv`. Oba fajla se mijenjaju u istom commitu kao i kod.

Prvi unosi su osnove **B0** i **B1**, izmjerene 2026-11-09 na istom računaru. Svi pojedinačni
uzorci po fazi su u `perf/results.csv`.

**Važno za M4:** P-001 i P-002 su izmjereni na PC-1 (Apple M4, ARM, AppleClang). Ostaju kao
izmjereni podaci, ali **nisu osnova za M4**:
- pravilo traži poređenje s osnovom na istom računaru u istoj sesiji;
- tehnike iz laba (AVX2) na ARM-u ne postoje.

Prije prve M4 izmjene, onaj ko radi M4 mjeri B0 i B1 na svom x86 računaru, upisuje ih kao nove
unose s otiskom tog računara i snima referencu na tom računaru (VERIFICATION.md, odjeljak 3). To
radi tek kad je ε konačno izabran (MATH.md, odjeljak 3, nalaz o divergenciji), jer ε mijenja i
vremena i rezultat.

**Stanje (2026-11-09):** ε = 5 je konačan (odluka D9). M4 nastavlja Ermin na **PC-2**; PC-2 osnove i
referenca su u odjeljku 6. Unosi M4-001 do M4-005 (odjeljak 5) vrijede za PC-1 i AppleClang. Opseg M4 je skraćen
(odluka D11); zbir M4 prema B0/B1 je u odjeljku 7.

**CPU niti (D18):** hipoteza je da dijeljenje slojeva ubrzava veće mreže, dok pokretanje/sinhronizacija niti
može usporiti male mreže. Prvi protokolarni rezultat je P-003 ispod. Stariji brojevi iz PR-a ostaju orijentacioni.

---

## 1. Otisci računara tima

Popuniti jednom po računaru, a promijeniti kad se promijeni nešto od ovoga (drajver, kompajler,
plan napajanja).

| Oznaka | Vlasnik | Procesor | Jezgara/niti | L2 / L3 | RAM | AVX2 | Kompajler | Napomena |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| PC-1 | Adi | Apple M4 | 10/10 | L2 4 MiB / L3 nije prijavljen | 16 GiB | AVX2 ne, ARM NEON da | AppleClang 21.0.0.21000101 | macOS 25.6.0 |
| PC-2 | Ermin | AMD Ryzen 5 5500 (Zen 3) | 6/12 | L2 6×512 KiB / L3 16 MiB | 32 GiB (2×16 DDR4, dvokanalno, 2400 MT/s) | AVX2 da, FMA da, AVX-512 ne | g++ 16.2.0 (MSYS2 UCRT64) | Windows 11 Pro 10.0.26300, plan napajanja High performance; puna tabela u PROFILE.md |
| PC-3 | | | | | | | | |

Komanda za procesor (PowerShell):
`Get-CimInstance Win32_Processor | Select Name,NumberOfCores,NumberOfLogicalProcessors,L2CacheSize,L3CacheSize`

---

## 2. Šablon unosa (kopirati za svaku izmjenu)

```
### P-XXX: <kratak naslov>

- Datum / autor / računar: <YYYY-MM-DD> / <ime> / <PC-n>
- Commit: <kratki hash> (osnova: <kratki hash>)
- Nivo i tehnika: <nivo 1, T8 omp simd | nivo 2, OpenMP niti | ...>
- Jezgro / faza: <npr. Projection::jacobi>
- Hipoteza: <šta očekujem i zašto>
- Parametri: mreža <64^3>, Jacobi iteracija <40>, niti <1>, koraka <100 + 10 zagrijavanja>
- Gradnja: <Release>, oznake <-O2 ...>, kompajler <g++ 16.2.0>
- Uslovi: <priključen, visoke performanse, drugi programi zatvoreni>

| Varijanta | Medijan (ms) | Min (ms) | Raspon (ms) | GB/s | E |
| :--- | ---: | ---: | ---: | ---: | ---: |
| Osnova | | | | | |
| Nova | | | | | |

- Ubrzanje S = T_osnova / T_nova =
- Delta Δ = (T_osnova - T_nova) / T_osnova =
- Tačnost: najveća razlika prema referentnom rezultatu = <vrijednost>, testovi <prolaze / ne prolaze>
- Zaključak: <ZADRŽATI | ODBACITI | JOŠ MJERITI>
- Šta smo naučili: <jedna do dvije rečenice, i kad nije pomoglo>
```

---

## 3. Unosi

| ID | Datum | Računar | Nivo / tehnika | Jezgro | Mreža | Niti | S | Δ | Zaključak |
| :--- | :--- | :--- | :--- | :--- | :--- | ---: | ---: | ---: | :--- |
| P-001 | 2026-11-09 | PC-1 | M3 / bez vektorizacije | svi koraci | 32³–128³ | 1 | — | — | baseline |
| P-002 | 2026-11-09 | PC-1 | M3 / compiler default | svi koraci | 32³–128³ | 1 | 1.58–1.64x | 36.55–38.89% | baseline |
| P-003 | 2026-11-15 | PC-1 | CPU / std::thread slojevi | cijeli korak | 32³–128³ | 2, 4, 6, 10 | 0.90–3.25x | -10.92–69.25% | brže na 64³–128³; mali grid zavisi od niti |
| P-004 | 2026-11-17 | PC-2 | D19: tim niti za cijeli korak, wavefront Jacobi, fuzija | cijeli korak | 32³–128³ | 1, 6, 12 | 2.08–3.00x (6 niti, zadano); 2.38–3.59x (12) | 52.0–66.7% (6) | brže na svim mrežama, bit po bit isto; serijski 128³ 1.45x |
| P-005 | 2026-11-17 | PC-2 | D20: topli start, red-black SOR, spavanje niti | cijeli korak | 64³, 128³ | 6 | 1.16–1.62x prema P-004 | 14.1–38.3% | rezultat NIJE bit po bit isti (manji reziduum); CPI 64³ 1.11 → 0.41 |

(Ispod tabele idu puni unosi po šablonu, najnoviji na kraju.)

### P-003: Eksperimentalni CPU backend naspram serijskog

- Datum / autor / računar: 2026-11-15 / Adi / PC-1 (Apple M4, 10 hardverskih niti, 16 GiB RAM)
- Commit: `bb42b7f-dirty` (osnova: `bb42b7f`)
- Nivo i tehnika: eksperimentalni `std::thread`, podjela po z-slojevima
- Jezgro / faza: cijeli `SmokeSolver::step`
- Hipoteza: veće mreže će se ubrzati kad se jezgra podijele po slojevima; na malim mrežama trošak sinhronizacije može pojesti dobitak.
- Parametri: 32³, 64³, 96³, 128³; K=40; ε=5; 2 zagrijavanja + 10 mjerenih koraka po pokretanju; 3 naizmjenične runde; 1, 2, 4, 6 i 10 niti.
- Gradnja: Release, AppleClang 21.0.0.21000401, `-O3 -DNDEBUG`; bez AVX2 kernela.
- Uslovi: isti računar i sesija; redoslijed varijanti rotiran kroz runde.
- Sirovi podaci: `perf/rounds/2026-11-15_cpu_parallel/`; sažetak po D10 u `perf/results.csv`.

| Mreža | Niti | Medijan ukupno (ms/korak) | S | Δ | Rasp. medijana rundi (ms) | Presuda D10 |
| :--- | ---: | ---: | ---: | ---: | ---: | :--- |
| 32³ | 1 | 2.156334 | 1.000 | 0.00% | 1.554874–2.163125 | osnova |
| 32³ | 2 | 1.307376 | 1.649 | 39.37% | 1.259437–1.766477 | brže |
| 32³ | 4 | 1.207313 | 1.786 | 44.01% | 1.205416–1.210395 | brže |
| 32³ | 6 | 1.863854 | 1.157 | 13.56% | 1.699875–1.884980 | šum |
| 32³ | 10 | 2.391707 | 0.902 | -10.92% | 2.222272–2.564813 | šum |
| 64³ | 1 | 11.139146 | 1.000 | 0.00% | 11.128832–11.258354 | osnova |
| 64³ | 2 | 6.735500 | 1.654 | 39.53% | 6.710938–8.846459 | brže |
| 64³ | 4 | 4.579999 | 2.432 | 58.88% | 4.479355–4.712645 | brže |
| 64³ | 6 | 6.029229 | 1.848 | 45.87% | 5.825271–6.030792 | brže |
| 64³ | 10 | 6.661104 | 1.672 | 40.20% | 6.484916–6.946187 | brže |
| 96³ | 1 | 75.046979 | 1.000 | 0.00% | 74.528250–75.368207 | osnova |
| 96³ | 2 | 40.185729 | 1.868 | 46.45% | 39.885458–40.407063 | brže |
| 96³ | 4 | 23.222210 | 3.232 | 69.06% | 23.062208–25.255355 | brže |
| 96³ | 6 | 25.333395 | 2.962 | 66.24% | 24.523208–25.887959 | brže |
| 96³ | 10 | 23.078353 | 3.252 | 69.25% | 22.980814–25.074832 | brže |
| 128³ | 1 | 154.670375 | 1.000 | 0.00% | 151.157874–154.994354 | osnova |
| 128³ | 2 | 103.245624 | 1.498 | 33.25% | 103.130063–103.506542 | brže |
| 128³ | 4 | 73.548416 | 2.103 | 52.45% | 59.879604–74.280791 | brže |
| 128³ | 6 | 66.497084 | 2.326 | 57.01% | 66.397564–67.201188 | brže |
| 128³ | 10 | 64.355082 | 2.403 | 58.39% | 63.877522–64.695480 | brže |

Svi kandidati na 64³–128³ su brži po D10 na ovom računaru. Na 32³ rezultat za 2 i 4 niti je brži, a 6 i 10 niti
ne prolaze prag protiv šuma. Neki pojedinačni koraci imali su vanjske skokove (min/max u sirovim CSV-ovima), pa se
ovi medijani ne prenose na druge računare. Ovo nije dokaz za Ryzen/Windows; treba ponoviti na PC-2.
Testovi tačnosti porede cijelo polje gustoće bit po bit za 32³, 64³, 96³ i 128³, nekubne mreže i čvrste/porozne ćelije.
Mjerenje barijere nije izolovano; Jacobi vrijeme u sirovim CSV-ovima uključuje samu barijeru i ostali rad iteracije.

### P-004: D19, najbrža verzija koja ostaje bit po bit ista (PC-2)

- Datum / autor / računar: 2026-11-17 / Ermin (Claude CLI) / PC-2 (Ryzen 5 5500, 6 jezgara / 12 niti, L3 16 MiB,
  DDR4-2400 dvokanalno; Windows 11, Smart App Control uključen)
- Commit: `81a6949-dirty` (osnova: `81a6949`, isti kod na `main`, izgrađen iz čistog git worktree-a)
- Nivo i tehnika: niti (`std::thread`, D19) + nivo 2 sekvencijalno (vremensko blokiranje, fuzija jezgara) + T8 `omp simd`
- Gradnja: Release, g++ 16.2.0 (MSYS2 UCRT64), `-O3 -DNDEBUG`, AVX2 po fajlu kao u M4, `-fopenmp-simd` za solver,
  oba `smoke_bench` statički linkovana (`-static`, kao `smoke_demo`; dinamički linkovan program je Smart App Control
  blokirao). Bez `-ffast-math`, bez FMA, bez `-march=native`.
- Uslovi: računar u upotrebi (nije umiren), plan napajanja High performance.
- Tačnost: 68/68 testova (uključujući novi `D19 step matches the pre-D19 serial step bit for bit`: 7 mreža, s
  preprekama i bez, 1/2/3/6 niti, 7 oblika talasa, K = 0, 1, parno, neparno); `smoke_bench --verify
  serial_64_100steps_pc2.bin` daje 0 različitih ćelija za 0, 1, 2, 5, 6 i 12 niti.

**Izmjene** (redom kako su urađene; svaka je provjerena testovima prije mjerenja):

1. **Cijeli korak u jednom timu niti** (`runStep` u `SmokeSolver.cpp`, `ThreadPool.h`). Prije: oko 8 buđenja niti po
   koraku (mutex + condition variable) i `std::barrier` u Jacobiju. Sada: jedno buđenje po koraku, faze odvojene spin
   barijerom (atomski brojač + `pause`; poslije 4096 pokušaja `yield`). Radne niti se vežu za jezgra
   (`pinCurrentThread`): bez toga je Windows stavljao dvije niti na isto jezgro (64³, 6 niti: 3.13 → 2.76 ms).
2. **Rubni uslovi po slojevima** (`setBoundarySlab`): svaka nit popunjava ghost ćelije svojih planova; prije je
   `setBoundary` cijelog polja bio serijski dio (CPI 2.2 na 128³).
3. **Vorticity confinement paralelno i s manje prometa**: prolaz 1 piše samo |ω|, prolaz 2 ponovo računa ω iz u, v, w
   (isti izrazi) i piše novu brzinu u u0, v0, w0. 11 tokova podataka umjesto 17.
4. **Gradijent pritiska spojen s advekcijom skalara** (`correctAdvectRow2`): advekcija čita brzinu samo u svojoj
   ćeliji, pa se ispravka računa u istom prolazu. Vrijeme gradijenta se zato sada broji u "advekciju skalara"
   (zato je ta faza serijski sporija u tabeli, a projekcija brža).
5. **Jacobi s vremenskim blokiranjem** (`jacobiWavefront`): talas od D iteracija ide kroz mrežu po z, svaka iteracija
   L ravni iza prethodne; P ravni po "ticku", barijera poslije svakog ticka. Prva iteracija ne čita stari pritisak
   (`(+0 − div)/6`, isti bitovi), pa `pressure.fill(0)` otpada. S preprekama se `extendIntoSolids` radi po ravni, s
   kašnjenjem od jednog bloka. Oblik (D, P) je izmjeren (tabela ispod).
6. **Izvor**: ghost ćelije se osvježavaju samo za ravni koje je izvor promijenio.

**Podešavanje oblika talasa** (Jacobi iteracija, medijan 20 koraka, ms; jedno pokretanje po obliku, orijentaciono):

| Mreža, niti | D=1, P=nz (obična petlja) | D=4, P=4 | D=8, P=1 | D=8, P=2 | D=12, P=2 | D=20, P=1 |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64³, 6 niti | 0.0416 | **0.0344** | 0.0386 | 0.0383 | 0.0429 | 0.0391 |
| 128³, 6 niti | 0.924 | 0.530 | 0.338 | 0.344 | 0.312 | **0.276** |
| 128³, 1 nit (D=1..40, P=1) | 1.201 (D=1) | 0.696 (D=4) | 0.630 | — | 0.634 | **0.621** |

Izabrano: tri polja ≤ 8 MiB (staju u L3) → D=4, P=4; inače D=20, P=1 (`chooseShape`).

**Mjerenje po D10** (5 naizmjeničnih rundi, rotiran redoslijed, 100 koraka + 10 zagrijavanja po pokretanju; sirovi
podaci `perf/rounds/2026-11-17_d19_max_performance/`; osnova `base_ser` = serijska M4 verzija na `main`):

| Mreža | `base_par6` (stari backend, 6 niti) | `new_ser` (nova, 1 nit) | `new_par6` | `new_par12` | Šum osnove (ms) |
| :--- | :--- | :--- | :--- | :--- | ---: |
| 32³ | 0.44x (sporije) | 1.00x (šum) | 2.08x | **2.52x** (0.913 → 0.363 ms) | 0.041 |
| 64³ | 2.03x | 1.04x (šum) | 2.91x | **3.59x** (7.37 → 2.05 ms) | 0.375 |
| 96³ | 1.95x | 1.01x (šum) | 2.30x | **2.38x** (27.8 → 11.7 ms) | 2.05 |
| 128³ | 1.40x | **1.45x** | **3.00x** (89.8 → 29.9 ms) | 2.82x | 1.40 |

Sve presude za `new_par6` i `new_par12` su "faster" (veće od šuma i brže u svakoj rundi). Jacobi iteracija na 128³:
osnova 1.169 ms, nova serijska 0.569 ms (2.05x), nova 6 niti 0.264 ms (4.43x). Nova serijska je na 32³ do 96³
jednaka osnovi (šum): tamo polja staju u keš, pa blokiranje nema šta da uštedi.

**Šta nije pomoglo (zapisano po pravilu):**
- **Ručni AVX2 `vgatherdps` za advekciju** (`Advection_gather_avx2.cpp`, bit po bit isto): na Zen 3 sporiji od g++-ove
  emulacije (skalarna učitavanja): advekcija brzine 64³ 1.79 → 2.42 ms, 128³ 14.9 → 20.1 ms (3 runde, uvijek sporije).
  Ostavljeno isključeno (`SMOKE_ADVECTION_GATHER=OFF`), dostupno kao `KernelIsa::Avx2Intrinsics`.
- **`-mno-gather`**: bez efekta, g++ ni bez njega ne koristi `vgatherdps` (objdump: 0 instrukcija).
- **12 niti (svi logički procesori)**: medijan je na 64³ bolji (2.05 prema 2.53 ms), na 128³ lošiji (2.82x prema
  3.00x), ali su se u rundama 2, 4 i 5 pojavili pojedinačni koraci od 0.5 do 2.1 s (96³ i 128³): kad drugi program
  treba procesor, mora istisnuti jednu vezanu nit tima, pa cijeli tim čeka na barijeri. Sa 6 niti takvog koraka nije
  bilo. **Zadano je zato 6 niti (jedna po fizičkom jezgru)**; 12 se bira sa `--niti 12`.

**CPI (uProf `assess_ext`, 2026-11-17, Release `smoke_prof --version m4|d19`, iste mreže):**

| Verzija | 64³ CPI cijeli program | 64³ bez čekanja na barijeri | 128³ CPI | 128³ bez čekanja | Jacobi CPI 128³ |
| :--- | ---: | ---: | ---: | ---: | ---: |
| M4 (stara serijska) | 0.479 | 0.479 | 0.859 | 0.859 | 1.31 |
| D19, 1 nit | 0.474 | 0.474 | 0.768 | 0.768 | 1.19 |
| D19, 6 niti | 1.226 | 0.737 | 1.202 | 1.013 | 0.88 |
| D19, 12 niti | 2.262 | 1.061 | 2.327 | 1.763 | 1.60 |

- Pod profilerom (Hyper-V) korak traje mnogo duže nego bez njega (128³ M4: 125 ms prema 90 ms; D19 1 nit 113 ms
  prema 62 ms; 64³ 6 niti 6.0 ms prema 2.5 ms), pa ovi brojevi opisuju rad pod profilerom, ne stvarni rad.
- S nitima CPI **raste**: dio ciklusa su niti koje čekaju na barijeri (`pause`, CPI oko 8; 64³ sa 6 niti 44%
  ciklusa), a ostatak čeka dijeljeni L3 i RAM. CPI nije mjera brzine: verzija s najvećim CPI je najbrža.
- Funkcije su nađene preko tabele simbola `.exe` (`nm`), jer Release gradnja nema `-g`; profilna gradnja (`-g`) je
  u ovoj sesiji bila blokirana (Smart App Control).

- Zaključak: **ZADRŽATI**. Oznake u CSV-u: `PC2-20261117-D19-*`.
- Šta smo naučili: na 128³ je usko grlo bilo pomjeranje podataka (Jacobi kroz RAM 40 puta po koraku), pa je
  vremensko blokiranje dalo više od niti; na 64³ je granica propusnost L3 keša, koju dijele sve niti.

### P-005: D20, topli start, red-black SOR i niti koje spavaju (PC-2)

- Datum / autor / računar: 2026-11-17 / Ermin (Claude CLI) / PC-2 (kao P-004)
- Commit: `1bcff97-dirty` (osnova: `1bcff97`, D19). Gradnja kao u P-004.
- Nivo i tehnika: nivo 2 (red-black GS / SOR, topli start; **mijenjaju rezultat**, odluka D20) + način čekanja niti.
- Hipoteze: (1) topli start smanjuje broj iteracija za isti kvalitet, jer se pritisak sporo mijenja; (2) red-black
  konvergira brže po iteraciji; (3) niti koje spavaju ne troše cikluse na čekanje, pa CPI pada, a korak je sporiji.
- Tačnost: 71/71 testova (novi: red-black i topli start daju iste bitove za 1/2/3/6 niti i oba načina čekanja, s
  preprekama i bez; spavanje s referentnim rješavačem daje referentni rezultat; red-black i SOR konvergiraju brže od
  Jacobija). `--verify` sa zadanim parametrima: 0 različitih ćelija (serijski i 6 niti).
- Kvalitet (reziduum Poissonove jednačine, `smoke_bench --quality`): MATH.md, odjeljak 5.1.

**Vrijeme po D10** (5 naizmjeničnih rundi, 100 + 10 koraka, 6 niti; osnova `ref_spin` = D19 sa zadanim
parametrima; sirovi podaci `perf/rounds/2026-11-17_d20_solvers/`):

| Varijanta | 64³ cijeli korak (ms) | S | 128³ cijeli korak (ms) | S |
| :--- | ---: | ---: | ---: | ---: |
| `ref_spin` (Jacobi K=40, od nule, vrtenje) | 2.52 | 1.00 | 29.8 | 1.00 |
| `ref_block` (isto, niti spavaju) | 3.04 | 0.83 (sporije) | 34.0 | 0.88 (sporije) |
| `warm10_spin` (Jacobi K=10, topli start) | 1.56 | **1.62** | 22.2 | **1.35** |
| `warm10_block` | 1.85 | 1.36 | 24.5 | 1.22 |
| `rb15w6_spin` (red-black ω=1.5, K=6, topli) | 1.91 | 1.32 | 25.3 | 1.18 |
| `rb15w6_block` (**vizualizacija**) | 2.17 | 1.17 | 25.6 | 1.16 |

Sve presude su iznad šuma (64³ šum 0.23 ms, 128³ 1.17 ms) i iste u svakoj rundi. Prema serijskoj M4 verziji (P-004,
7.37 / 89.8 ms): `warm10_spin` 4.7x / 4.0x, `rb15w6_block` 3.4x / 3.5x.

**Spavanje i oblik talasa:** kad niti spavaju, jedna barijera košta mikrosekunde, pa wavefront s mnogo tickova
postaje skup (64³, topli Jacobi K=10: 3.6 ms s D=4,P=4). Za male mreže se tada bira obična petlja (D=1, P=nz):
1.8 ms (`chooseShape`, `Team::blockingWait`). Na 128³ ostaje D=20, P=1 (24.4 ms; D=10,P=2..4 isto u šumu).

**CPI** (uProf `assess_ext`, Release `smoke_prof --version d19 --niti 6`, 2026-11-17; isti postupak i ista
napomena o profileru kao u P-004; vrijeme pod profilerom se ne koristi):

| Varijanta | CPI 64³ | ciklusa u čekanju | CPI 128³ | ciklusa u čekanju |
| :--- | ---: | ---: | ---: | ---: |
| M4 serijska (P-004, za poređenje) | 0.479 | 0% | 0.859 | 0% |
| `ref_spin` | 1.110 | 38.6% | 1.206 | 16.8% |
| `ref_block` | 0.693 | 1.3% | 1.046 | 1.1% |
| `warm10_spin` | 0.834 | 22.2% | 1.238 | 9.0% |
| `warm10_block` | 0.626 | 0.8% | 1.143 | 0.8% |
| `rb15w6_block` | **0.414** | 0.8% | **0.742** | 0.2% |

- Spavanje skida cikluse čekanja (CPI oko 7 do 8 po instrukciji `pause`) iz brojanja: CPI pada za 0.1 do 0.4.
- Red-black jezgro ima CPI 0.29 do 0.38. **Ispravka (2026-11-17, pregled izvještaja v2):** jezgro NIJE
  vektorizirano, iako ima `#pragma omp simd`: g++ uslovni upis pretvori u skok ("not vectorized: unsupported control
  flow in loop", `-fopt-info-vec-all`; objdump: samo `vaddss` / `vdivss`, nijedan `ymm`). Nizak CPI je zato CPI
  skalarnog koda: mnogo jeftinih instrukcija po ćeliji, a ne bolja upotreba procesora. I to je primjer da CPI nije
  mjera brzine. Prava vektorska verzija bi tražila ručni blend (intrinsics) i vjerovatno bila brža, uz viši CPI;
  nije urađeno ni izmjereno.
- Zaključak: **ZADRŽATI kao opcije**; vizualizacija koristi `rb15w6_block` (Ermin: CPI prije brzine). Najbrža
  varijanta s kvalitetom iznad reference je `warm10_spin`. Oznake u CSV-u: `PC2-20261117-D20-*`.

### P-007: D26, OpenMP niti umjesto `std::thread` (PC-2)

- Datum / autor / računar: 2026-12-06 / Ermin (Claude CLI) / PC-2 (Ryzen 5 5500, 6 jezgara / 12 niti, 2 × 16 GiB 2400 MT/s)
- Commit: `4e5c041` (osnova: `309dbcb`, `main` sa `std::thread` timom iz D19). Stare verzije: `73ceb9e` (M3), gradnje
  B0 (bez vektorizacije) i B1 (zadane opcije).
- Nivo i tehnika: paralelni dio, OpenMP niti (odluka D26). Ista podjela posla i isti redoslijed kao D19, pa je
  **rezultat bit po bit isti**; mijenja se samo ko pravi niti i barijere (`#pragma omp parallel` / `barrier` / `single`).
- Hipoteza: brzina ostaje ista u šumu. Libgomp barijera je i sama "vrti pa spava", kao naša iz D19 / D20, a rad po
  ćeliji se ne mijenja. Na maloj mreži (32³) libgomp barijera može biti skuplja od naše ručne.
- Parametri: finalna verzija (red-black SOR ω = 1.5, K = 6, topli start, `--block`), 6 niti; stare verzije na jednoj
  niti sa zadanim parametrima (Jacobi K = 40 od nule). 100 koraka + 10 zagrijavanja, mreže 32³ do 128³.
- Gradnja: Release, g++ 16.2.0 (MSYS2 UCRT64), `-O3 -DNDEBUG`, AVX2 po fajlu, `-fopenmp` (libgomp statički), `-static`.
- Tačnost: 84/84 testova; `smoke_bench --verify` bit po bit isto sa 1, 6 i 12 niti; `smoke_bench --quality` daje iste
  brojeve kao 2026-11-30 (reziduum 0.00820 / 0.01177 / 0.01537 na 64³ / 96³ / 128³).
- **Uslovi: računar NIJE bio miran.** Za vrijeme mjerenja su radili Discord, Overwolf, Epic Games Launcher i snimanje
  ekrana (`wgc_renderer_host`). Ista finalna verzija je 2026-11-30 na 64³ imala 1.8 ms, a sada 3.1 ms, i medijani rundi
  se razlikuju i do 2x. Šum je zato veći od svake razlike OpenMP / `std::thread`.

**Vrijeme po D10** (10 naizmjeničnih rundi, cijeli korak, medijan medijana rundi; sirovi podaci
`perf/rounds/2026-12-06_omp/`, sažetak `perf/summarize_rounds.sh perf/rounds/2026-12-06_omp std6 t6 t6p`):

| Varijanta | 64³ ms (raspon medijana rundi) | S | 96³ ms | S | 128³ ms | S |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `std6`: `std::thread`, osnova | 3.09 (2.19 do 3.99) | 1.00 | 13.38 (9.90 do 16.22) | 1.00 | 33.02 (25.31 do 36.11) | 1.00 |
| `t6`: OpenMP, `OMP_WAIT_POLICY` nije postavljen (**vizualizacija**) | 3.13 (2.04 do 4.35) | 0.99 šum | 12.28 (9.19 do 14.44) | 1.09 šum | 30.36 (22.97 do 34.92) | 1.09 šum |
| `t6p`: OpenMP, `OMP_WAIT_POLICY=passive` | 3.53 (2.06 do 4.23) | 0.88 šum | 13.24 (8.60 do 15.42) | 1.01 šum | 32.22 (24.13 do 35.32) | 1.02 šum |

- Šum osnove (raspon medijana rundi): 64³ 1.81 ms, 96³ 6.32 ms, 128³ 10.80 ms. Nijedna razlika nije veća, pa po D10
  **nema dokazanog ubrzanja ni usporenja**.
- 32³ (nije u izvještaju): OpenMP je sporiji u svih 10 rundi (1.26 prema 0.87 ms), ali i to ostaje unutar šuma
  (0.71 ms). Na tako maloj mreži korak traje manje od milisekunde, pa je cijena barijere vidljivija. Hipoteza: libgomp
  barijera je skuplja od naše spin barijere; nije izmjereno posebno.

**Skaliranje s brojem niti** (OpenMP, ista sesija; S prema istoj verziji s 1 niti):

| Niti | 64³ ms / S | 96³ ms / S | 128³ ms / S |
| ---: | ---: | ---: | ---: |
| 1 | 8.51 / 1.00 | 30.21 / 1.00 | 66.31 / 1.00 |
| 2 | 4.35 / 1.96 | 16.41 / 1.84 | 51.79 / 1.28 |
| 3 | 3.44 / 2.47 | 13.60 / 2.22 | 40.29 / 1.65 |
| 4 | 3.48 / 2.44 | 12.85 / 2.35 | 32.74 / 2.03 |
| 6 | 3.13 / 2.72 | 12.28 / 2.46 | 30.36 / 2.18 |
| 12 | 13.34 / 0.64 | 21.20 / 1.42 | 60.03 / 1.10 |

Sa 12 niti (sve logičke) pojedini koraci traju 1.3 do 2 s (najsporiji 1954 ms na 64³): isti zastoj kao u P-004, kad drugi
program uzme procesor jednoj niti tima. Zato ostaje 6 niti (jedna po fizičkom jezgru).

**Finalna prema starim verzijama** (ista sesija, za karticu "Testovi kroz sva tri nivoa"):

| Mreža | Naivna M3 (B0) ms | M3 + auto-vekt. (B1) ms | Finalna ms | S prema B0 | S prema B1 |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 64³ | 30.33 | 21.32 | 3.13 | **9.70** | **6.82** |
| 96³ | 101.10 | 73.92 | 12.28 | 8.24 (šum) | 6.02 |
| 128³ | 233.27 | 198.11 | 30.36 | **7.68** | **6.52** |

Presude su "faster" u svakoj rundi, osim 96³ prema B0, gdje je jedna runda B0 trajala 356 ms (šum osnove 277 ms).
Finalna verzija rješava pritisak drugačije (D20), pa rezultat nije bit po bit isti kao M3; kvalitet je u MATH.md, 5.1.

**CPI** (uProf `assess_ext`, Release `smoke_prof --version d19 --niti 6`, iste opcije; sesije `2026-12-06_omp_ebp` i
`2026-11-30_nivoi_ebp`; zbir svih funkcija programa; pod profilerom korak je sporiji, pa se vrijeme odatle ne koristi):

| Mreža | `std::thread` (2026-11-30) | OpenMP (2026-12-06) |
| :--- | ---: | ---: |
| 64³ | 0.427 | 0.407 |
| 96³ | 0.622 | 0.591 |
| 128³ | 0.735 | 0.697 |

Sesije su iz različitih dana i različitog opterećenja računara, pa je razlika CPI-ja procjena, ne dokaz. Čekanje niti u
OpenMP sesiji na 64³: 0.17 % uzoraka.

- Zaključak: **ZADRŽATI** (D26). Predmet traži OpenMP; brzina je ista u šumu, a rezultat bit po bit isti. Vizualizacija
  radi bez `OMP_WAIT_POLICY` (libgomp kratko vrti pa spava). Oznake u CSV-u: `PC2-20261206-D26-*`.
- Šta smo naučili: ručni tim niti iz D19 je, uz isti raspored posla, jednako brz kao OpenMP; OpenMP daje isto s manje
  vlastitog koda (`ThreadPool.h`, 244 linije, je obrisan). Ponoviti mjerenje na mirnom računaru ako zatreba tačniji S.

### P-001: B0 serijska osnova bez vektorizacije

- Datum / autor / računar: 2026-11-09 / Adi / PC-1
- Commit: radno stablo zasnovano na `58d0e18` (M3 izmjene nisu commitane)
- Nivo i tehnika: osnova B0, kompajlerska vektorizacija isključena
- Jezgro / faza: cijeli `SmokeSolver::step`, vremena po fazi
- Parametri: 32³, 64³, 96³, 128³; K=40; dt=1/60; ε=5; 10 zagrijavanja + 100 mjerenih koraka; jedna nit
- Gradnja: Release, AppleClang 21.0.0.21000101, `-O3 -DNDEBUG -fno-vectorize -fno-slp-vectorize`
- Otisak: Apple M4, 10 hardverskih niti, 16 GiB RAM; ARM NEON; L2 4 MiB; L3 nije prijavljen.

| Mreža | Izvor (ms) | Sile (ms) | Advekcija brzine (ms) | Projekcija (ms) | Advekcija skalara (ms) | Ukupno (ms) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | 0.007791 | 0.217959 | 0.561250 | 1.971563 | 0.374854 | 3.140813 |
| 64³ | 0.037604 | 1.714521 | 4.663250 | 15.060250 | 3.065021 | 24.569354 |
| 96³ | 0.106792 | 6.537209 | 15.334167 | 49.459896 | 10.256250 | 81.797000 |
| 128³ | 0.298479 | 15.693500 | 36.161250 | 118.246688 | 24.190709 | 194.667542 |

### P-002: B1 serijska osnova s podrazumijevanim optimizacijama

- Datum / autor / računar: 2026-11-09 / Adi / PC-1
- Commit: radno stablo zasnovano na `58d0e18` (M3 izmjene nisu commitane)
- Nivo i tehnika: osnova B1, podrazumijevana vektorizacija kompajlera
- Jezgro / faza: cijeli `SmokeSolver::step`, vremena po fazi
- Parametri: isti scenarij kao P-001; rezultati su medijani 100 uzoraka po fazi.
- Gradnja: Release, AppleClang 21.0.0.21000101, `-O3 -DNDEBUG`
- Kalibracija: B1 memorijski triad 50.365 GB/s, zavisni lanac 1.680 ns/operaciju; B0 triad
  57.007 GB/s, lanac 1.662 ns/operaciju. Ovo su približne vrijednosti: ponovljena kalibracija je
  varirala, pa se `E` ne koristi kao kriterij za zaključke iz M3.
- Uslovi: plan napajanja i pozadinsko opterećenje nisu posebno zabilježeni; rasponi ostaju u CSV-u.

| Mreža | Izvor (ms) | Sile (ms) | Advekcija brzine (ms) | Projekcija (ms) | Advekcija skalara (ms) | Ukupno (ms) | `f` projekcije |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | 0.006125 | 0.215146 | 0.558875 | 0.834875 | 0.371688 | 1.992979 | 41.89% |
| 64³ | 0.029125 | 1.637146 | 4.570938 | 5.622500 | 3.049812 | 15.014208 | 37.45% |
| 96³ | 0.092063 | 5.214584 | 15.411188 | 19.429500 | 10.253250 | 50.357813 | 38.58% |
| 128³ | 0.257750 | 11.999833 | 36.206334 | 47.546917 | 24.254750 | 120.484749 | 39.46% |

| Mreža | Ubrzanje cijelog koraka B0/B1 | Δ vremena | Projekcija najveća faza |
| :--- | ---: | ---: | ---: |
| 32³ | 1.576x | 36.55% | da |
| 64³ | 1.636x | 38.89% | da |
| 96³ | 1.624x | 38.44% | da |
| 128³ | 1.616x | 38.11% | da |

B0 i B1 dali su bitno identičan rezultat na svim mrežama (maksimalna razlika gustoće 0). Najveća
razlika u vremenu je u projekciji: B1 je 2.36–2.68x brži po toj fazi, dok advekcija brzine/skalara
ostaje približno jednaka. To potvrđuje da je projekcija dobar prvi cilj za M4; mjereni rasponi
(`min_ms`, `max_ms`) ostaju u CSV-u. Efikasnost E u CSV-u je modelirana propusnost po Jacobi
iteraciji podijeljena memorijskim triadom; vrijednost može preći 1 zbog ponovnog korištenja podataka
iz cachea i procjene bajtova po ćeliji.

---

## 4. Šema `perf/results.csv`

Jedna linija po mjerenom jezgru i varijanti u jednoj sesiji. Zaglavlje:

```
entry_id,date,machine,commit,base_commit,level,technique,stage,grid_nx,grid_ny,grid_nz,jacobi_iters,threads,steps,build_type,compiler,flags,variant,median_ms,min_ms,max_ms,gbps,efficiency_E,speedup_S,delta_pct,max_abs_diff,verdict
```

- `variant`: npr. `B0`, `B1`, `restrict`, `omp_simd`, `avx2`.
- `speedup_S` i `delta_pct` se računaju prema osnovi **iz iste sesije**.
- `max_abs_diff`: najveća razlika prema referentnom rezultatu (VERIFICATION.md, odjeljak 3).
- `verdict`: `keep`, `drop` ili `more`.
- Fajl se samo dopunjava; stari redovi se ne brišu.

## 5. M4a: prva mjerenja (2026-11-09)

- Računar: PC-1 (Apple M4, 10 hardverskih niti, 16 GiB RAM), macOS 25.6.0.
- Gradnja: Release, AppleClang 21.0.0.21000101, B1 `-O3 -DNDEBUG`; serijski, jedna nit.
- Protokol: ista sesija; 10 zagrijavanja + 100 uzoraka po mreži, medijan po koraku.
- Osnova: commit `73ceb9e` (M3), ponovo izmjerena neposredno prije eksperimenta. Mjerenje uključuje
  32³, 64³, 96³ i 128³; privremeni izlazi su korišteni za poređenje, bez mijenjanja M3 referentnog fajla.

### M4-001: T12 `restrict` i eksplicitni linearni indeksi u projekciji — ODBACITI

- Jezgra: divergencija, Jacobi iteracija i oduzimanje gradijenta pritiska.
- Hipoteza: `restrict` i sirovi pokazivači mogu ukloniti provjere aliasinga i trošak `Field3D::at()`.
- Tačnost: svi `smoke_tests` prolaze; nakon 100 koraka 64³ rezultat je bit-po-bit identičan i privremenoj
  M4 osnovi i postojećoj referenci (maks. apsolutna razlika 0).
- `S = T_B1_osnova / T_restrict`; `Δ = (T_osnova - T_restrict) / T_osnova`.

| Mreža | B1 osnova projekcije (ms) | `restrict` (ms) | S | Δ | Osnovni raspon (ms) | Odluka |
| :--- | ---: | ---: | ---: | ---: | ---: | :--- |
| 32³ | 0.833667 | 0.772709 | 1.0789x | 7.31% | 0.110709 | unutar raspona |
| 64³ | 5.576938 | 5.369583 | 1.0386x | 3.72% | 0.400875 | unutar raspona |
| 96³ | 19.061563 | 18.452730 | 1.0330x | 3.19% | 3.901001 | unutar raspona |
| 128³ | 46.082896 | 45.986709 | 1.0021x | 0.21% | 4.365125 | unutar raspona |

U svim veličinama razlika medijana je manja od raspona osnove, pa nema dokaza da poboljšanje nadilazi
šum. `restrict` izmjena je uklonjena; detaljni medijani, minimumi i maksimumi eksperimenta ostaju u
`perf/results.csv`.

### Profil kompajlera i preostali koraci nivoa 1

Clang-ov `-Rpass=loop-vectorize` izvještaj na B1 potvrđuje da su unutrašnje `i` petlje već vektorizirane
(vektorska širina 4) za divergenciju, Jacobi, korekciju gradijenta i uzgon. Unutrašnja `i` petlja je već
brzom memorijskom smjeru, pa T4/T5 ne zahtijevaju promjenu redoslijeda. Semi-Lagrangian advekcija se ne
vektorizira zbog trilinearnih čitanja na adresama zavisnim od brzine; to je sljedeći prioritet nakon
projekcije. Izvještaj pokazuje da petlja s granom izvora nije vektorizirana; vorticity confinement
postaje vektoriziran nakon M4-003.

Ovo nije zatvaranje M4a: T8 (`omp simd`) i AVX2 nisu dostupni u ovom PC-1 okruženju; T6 je naknadno
izmjeren za Jacobi u M4-004. Poravnanje je dio postojeće Field3D osnove, ali poređenje s neporavnatom
varijantom još nije urađeno. M4b nije započet.

### M4-002: T12 `restrict` i eksplicitni linearni indeksi u advekciji — ODBACITI

- Jezgra: advekcija brzine i skalara.
- Hipoteza: ograničavanje izlaznog buffera i izravni linearni indeksi smanjuju trošak `Field3D::at()`.
- Tačnost: nakon korekcije indeksiranja rezultati prolaze sve testove i 64³/100-step referencu bit-po-bit
  (maks. apsolutna razlika 0). Ulazni velocity pokazivači mogu aliasati jedan s drugim; zato nisu označeni
  kao `restrict`. Izmjena je vraćena na prvobitni kod.
- B1 usporedba s osnovom; sva poboljšanja i pogoršanja su manja od raspona mjerenja osnove.

| Mreža | Advekcija brzine S / Δ | Advekcija skalara S / Δ | Cijeli korak S / Δ |
| :--- | :--- | :--- | :--- |
| 32³ | 1.0032x / +0.32% | 1.0019x / +0.18% | 0.9999x / -0.01% |
| 64³ | 1.0006x / +0.06% | 1.0015x / +0.15% | 0.9954x / -0.46% |
| 96³ | 1.0015x / +0.15% | 0.9975x / -0.25% | 0.9983x / -0.17% |
| 128³ | 1.0032x / +0.32% | 1.0035x / +0.35% | 1.0035x / +0.35% |

Odluka: nema mjerljivog ubrzanja iznad šuma; ne zadržavati promjenu. `perf/results.csv` sadrži medijan,
minimum, maksimum, S i Δ za obje advekcijske faze i ukupni korak na sve četiri mreže.

### Ograničenja tehnika na PC-1

- T8 `#pragma omp simd`: nije primjenjiv s AppleClang 21 u ovom okruženju; kompajler odbija `-fopenmp`,
  a `-fopenmp-simd` ne uključuje podršku za direktivu. Nije dodavana neprepoznata pragma.
- T9/T15/T16 AVX2: nije primjenjivo na Apple M4/ARM NEON; nema AVX2 putanje koja bi se mogla mjeriti
  na ovom računaru.
- T4/T5: u svim glavnim jezgrima `i` je već najunutrašnja petlja, što odgovara contiguous memory layoutu.

### M4-003: T10 uklanjanje grananja u vorticity confinementu — ZADRŽATI ZA B1

- Jezgro: drugi prolaz `applyVorticityConfinement`, najskuplji dio faze Sile nakon uklanjanja grananja.
- Hipoteza: zamijeniti `if (|grad| > 0)` selekcijom s konačnim nazivnikom, kako bi kompajler mogao
  vektorizirati petlju.
- Tačnost: dodan test koji potvrđuje da ćelija s nultim gradijentom magnitude ne mijenja brzinu.
  Svi testovi prolaze; na 64³/100 koraka izmjereno je 31,394 različitih ćelija,
  `max_abs_diff=1.95503e-5`, relativna greška `1.50863e-6` (prag `1e-4`), pa `--verify` prolazi.
  Namjerno oštećena referenca prelazi prag i vraća izlazni kod 1.
- Kompajlerski izvještaj potvrđuje da petlja confinementa sada vektorizira (width 4).
- Mjereno B1 osnovno/izmijenjeno naizmjenično u dvije runde; 10 warmup + 100 uzoraka svaka.
  Tabela prikazuje omjer i delta iz prosječnih medijana dviju rundi. B0 je također izmjeren kao
  kontrola, bez kompajlerske vektorizacije.

| Mreža | B1 Sila: B1 / T10 medijani (ms) | S / Δ faze Sile | B1 cijeli korak: B1 / T10 medijani (ms) | S / Δ koraka |
| :--- | :--- | :--- | :--- | :--- |
| 32³ | 0.21467 / 0.16308 | 1.316x / +24.03% | 1.98622 / 1.93389 | 1.027x / +2.63% |
| 64³ | 1.29314 / 0.89363 | 1.447x / +30.89% | 14.63254 / 14.20392 | 1.030x / +2.93% |
| 96³ | 5.01451 / 3.35268 | 1.496x / +33.14% | 49.69826 / 48.04417 | 1.034x / +3.33% |
| 128³ | 11.77480 / 8.05106 | 1.463x / +31.62% | 118.42719 / 114.58237 | 1.034x / +3.25% |

Na B0 je faza Sile bila 9–14% sporija (S=0.87–0.92), pa je ova izmjena zadržana za zadanu B1
gradnju; B0 ostaje samo mjerna osnova. Cjelokupni korak pokazuje konzistentno poboljšanje u obje
naizmjenične runde, ali pojedinačni min–max rasponi su široki zbog sistemskih prekida; ne tumačiti
male promjene cijelog koraka kao preciznije od mjerenja. Sirovi medijani/min/max i obje varijante su u
`perf/results.csv`.

### M4-004: T6 blokiranje Jacobi ravnina (4 k × 8 j) — ODBACITI

- Hipoteza: rad na malim blokovima k/j poboljšava reuse šest-susjedskih pritisaka u kešu.
- Tačnost: svi testovi prolaze, a referenca ostaje unutar M4 relativnog praga.
- Rezultat: na svim veličinama Jacobi iteracija je 9–14% sporija; projekcija je 10–13% sporija, a cijeli
  korak 3.6–5.3% sporiji. Blokiranje mijenja sekvencu obilaska i narušava linearni streaming, bez koristi
  koja bi opravdala složenost. Izmjena je vraćena.

| Mreža | Jacobi S | Jacobi Δ | Projekcija S | Cijeli korak Δ |
| :--- | ---: | ---: | ---: | ---: |
| 32³ | 0.917x | -9.08% | 0.921x | -3.59% |
| 64³ | 0.874x | -14.38% | 0.881x | -5.27% |
| 96³ | 0.893x | -11.98% | 0.899x | -4.33% |
| 128³ | 0.893x | -12.04% | 0.900x | -4.34% |

### M4-005: T12 `restrict` i eksplicitni linearni indeksi u uzgonu — ODBACITI

- Hipoteza: sirovi pokazivači i unaprijed izračunati linearni indeksi smanjuju trošak `Field3D::at()`.
- Tačnost: svi `smoke_tests` prolaze; 64³/100-step `--verify` prolazi uz
  `max_abs_diff=1.95503e-5` i relativnu grešku `1.50863e-6` prema M3 referenci.
- Mjereno prema B1 T10 stanju, u istoj sesiji, 10 zagrijavanja + 100 uzoraka po mreži. Faza `forces`
  uključuje i uzgon i vorticity confinement.

| Mreža | Sile: osnova / nova (ms) | S | Δ | Cijeli korak: osnova / nova (ms) | S | Δ |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | 0.162729 / 0.163813 | 0.993x | -0.67% | 1.925543 / 1.933416 | 0.996x | -0.41% |
| 64³ | 0.866938 / 0.895062 | 0.969x | -3.24% | 14.150896 / 14.176875 | 0.998x | -0.18% |
| 96³ | 3.308646 / 3.376229 | 0.980x | -2.04% | 47.857021 / 47.816147 | 1.001x | +0.09% |
| 128³ | 8.091000 / 8.176042 | 0.990x | -1.05% | 114.811478 / 115.356645 | 0.995x | -0.47% |

Uzgon nije ubrzan ni na jednoj mreži, a faza Sile je sporija za 0.7–3.2%; sitna razlika ukupnog
koraka na 96³ je unutar varijacije mjerenja. Izmjena je vraćena. Sirovi medijani, minimumi i maksimumi
su sačuvani u `perf/results.csv`.

T11 provjera: prije M4, `Field3D` je već koristio 64-bajtno poravnanje i redni pitch zaokružen na
višekratnik od osam floatova; postojeći testovi provjeravaju poravnanje baze, pitch i indekse. Ovo
potvrđuje ispravnost rasporeda memorije, ali ne mjeri učinak u odnosu na neporavnati raspored, pa T11
se ne smatra uporedno iscrpljenim.

Napomena: odluke M4-001 do M4-005 donesene su po starom pravilu šuma (max − min svih koraka), na PC-1.
Od D10 vrijedi novo pravilo (OPTIMIZATION.md, odjeljak 4, tačka 5); PC-1 unosi se ne prepravljaju.

---

## 6. PC-2: osnove i nastavak M4 (2026-11-09)

Zajedničko za sve unose u ovom odjeljku:
- **Računar:** PC-2 (odjeljak 1), plan napajanja High performance. Pozadinsko opterećenje nije
  posebno kontrolisano; korisnik je zamoljen da ne koristi računar tokom mjerenja.
- **Gradnja:** Release, g++ 16.2.0 (MSYS2 UCRT64). B1 je `-O3 -DNDEBUG`, B0 je
  `-O3 -DNDEBUG -fno-tree-vectorize`.
- **Scenarij:** ε = 5, K = 40, dt = 1/60, jedna nit.
- **Protokol (D10):** `perf/run_rounds.sh`, 3 naizmjenične runde, svaka 10 zagrijavanja + 100 mjerenih
  koraka. Glavni broj je medijan medijana rundi. Šum je raspon medijana rundi osnove. Presude računa
  `perf/summarize_rounds.sh`.
- **Sesije:** 32³, 64³ i 128³ iz sesije 1. 96³ iz ponovljene sesije, jer je u sesiji 1 jedna runda
  M4-B0 bila poremećena (cijeli korak 352 ms umjesto oko 85 ms).
- **Tačnost:** svaka varijanta je prošla 42 ili 43 testa i `--verify` prema
  `serial_64_100steps_pc2.bin`, bit po bit isto (razlika 0).
- **Kalibracija:** `--calibrate` daje triad oko 107 GB/s, a teorijski maksimum dvokanalnog DDR4
  je oko 51 GB/s. Mjerenje kalibracije je vjerovatno pogrešno (nije provjereno), pa se **E ne
  računa** dok se ne provjeri. **Ispravljeno 2026-11-11 (odjeljak 8):** stari triad je bio 6 puta
  prevelik; ispravljena vrijednost je oko 17.9 GB/s, a teorijski maksimum ovog računara 38.4 GB/s
  (RAM radi na 2400 MT/s, ne na 3200).

### P2-001 / P2-002: osnove B0 i B1 na PC-2 (commit `73ceb9e`)

Medijani u ms po koraku, B0 / B1:

| Mreža | Izvor | Sile | Advekcija brzine | Projekcija | Advekcija skalara | Ukupno | S koraka (B0/B1) | `f` projekcije (B1) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | 0.0066 / 0.0048 | 0.286 / 0.267 | 0.618 / 0.618 | 1.345 / 0.673 | 0.515 / 0.514 | 2.787 / 2.094 | 1.331x | 32.2% |
| 64³ | 0.034 / 0.029 | 2.518 / 2.431 | 5.274 / 5.331 | 10.854 / 5.540 | 3.778 / 3.784 | 22.617 / 17.230 | 1.313x | 32.2% |
| 96³ | 0.145 / 0.130 | 12.324 / 9.726 | 17.752 / 17.807 | 37.367 / 19.119 | 12.140 / 12.202 | 81.670 / 59.171 | 1.380x | 32.3% |
| 128³ | 0.449 / 0.422 | 22.000 / 21.986 | 42.406 / 42.361 | 95.359 / 59.710 | 28.910 / 28.961 | 190.822 / 156.326 | 1.221x | 38.2% |

Nalazi:
- **Projekcija:** kompajler je sam vektorizira. Projekcija je u B1 1.6x (128³) do 2.0x (32³) brža,
  a Jacobi iteracija 1.65x do 2.2x. Na 128³ je dobitak manji jer polja više ne staju u L3 (16 MiB).
- **Advekcija** se ne vektorizira: S = 1.00 na svim mrežama, isto kao na PC-1.
- **Profil B1:** projekcija je najveća faza (32% do 38%). Odmah iza je advekcija brzine (27% do 31%),
  pa advekcija skalara i sile. Redoslijed jezgara za M4a na PC-2 je zato projekcija/Jacobi, pa
  advekcija.
- **96³ je na PC-2 bučna i u ponovljenoj sesiji.** Medijan runde faze Sile za B0 kreće se od 9.6 do
  13.9 ms, a projekcije za B0 od 37.3 do 45.3 ms. Zaključci na 96³ zato imaju najmanju težinu;
  uzrok nije istražen.

### P2-003: M4-003 (branchless vorticity confinement, Adi) ponovo izmjeren na PC-2: ZADRŽATI

- Osnova je B1 na `73ceb9e`, kandidat B1 na `c8f775d` (kod isti kao `eeb591d`). Kontrola: B0 obje verzije.
- **Tačnost:** na PC-2 je rezultat **bit po bit isti** kao M3. Razlika na PC-1 (1.5·10⁻⁶) je dakle
  posljedica drugačijeg kompajliranja na ARM-u, a ne promjene računa.

| Mreža | Sile: osnova / nova (ms) | S / Δ faze Sile | Presuda (D10) | Cijeli korak S / Δ | Presuda (D10) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 32³ | 0.267 / 0.222 | 1.205x / 17.0% | brže | 1.014x / 1.4% | brže |
| 64³ | 2.431 / 1.967 | 1.236x / 19.1% | brže | 1.035x / 3.4% | brže |
| 96³ | 9.726 / 9.409 | 1.034x / 3.3% | šum | 0.961x / −4.1% | šum |
| 128³ | 21.986 / 18.338 | 1.199x / 16.6% | brže | 1.039x / 3.7% | šum |

- **Kontrola B0:** faza Sile je i bez vektorizacije brža, S = 1.19 do 1.40. Na PC-1 je bila sporija.
- **Odluka:** zadržati. Faza Sile je mjerljivo brža na 32³, 64³ i 128³. Na 96³ je presuda šum
  (vidi gore). Cijeli korak dobija 1.4% do 3.7%, a na 128³ to je unutar šuma.
- Svi redovi su u `perf/results.csv` (oznake `PC2-20261109-BASE-*` i `PC2-20261109-M4-003-*`).

### M4-006: T10 uklanjanje suvišnih odabira u M4-003: ZADRŽATI (jednostavnije, bez ubrzanja)

- **Jezgro:** drugi prolaz `applyVorticityConfinement` (`Solver/src/stages/Forces.cpp`).
- **Hipoteza:** kad je gradijent nula, onda su `nx = ny = nz = 0`, pa je sila tačno 0. Zato su
  `hasGradient ? u + f : u` (tri puta) i tri dodatna čitanja brzine suvišni; dovoljan je `+=`.
  Manje operacija bi moglo malo ubrzati petlju.
- **Tačnost:** 43/43 testa; `--verify` prema PC-2 referenci daje bit po bit isto.
- **Mjerenje:** osnova je M4-003 (`18df554`), 3 naizmjenične runde.

| Mreža | Sile: osnova / nova (ms) | S / Δ | Cijeli korak S / Δ | Presuda (D10) |
| :--- | :--- | :--- | :--- | :--- |
| 32³ | 0.219 / 0.221 | 0.993x / −0.75% | 1.000x / −0.05% | šum |
| 64³ | 1.890 / 1.894 | 0.998x / −0.23% | 0.997x / −0.35% | šum |
| 96³ | 9.340 / 8.543 | 1.093x / 8.5% | 1.042x / 4.1% | šum (96³ bučna) |
| 128³ | 17.807 / 17.446 | 1.021x / 2.0% | 0.998x / −0.18% | šum |

- **Odluka:** ubrzanja nema. Kompajler je odabire vjerovatno već sveo na isto. Izmjena je ipak
  zadržana, jer kod čini jednostavnijim (manje operacija i čitanja), a rezultat je isti.
  Oznake u CSV-u: `PC2-20261109-M4-006-*`, presuda `keep_simpler`.

### Profil kompajlera za projekciju na PC-2 (T7, g++ `-fopt-info-vec`)

- Divergencija i Jacobi **jesu** vektorizirani, ali samo s 16-bajtnim vektorima (SSE, 4 floata), jer
  x86-64 bez `-mavx2` ima samo SSE2. Uz to su "versioned for possible aliasing": u toku rada se
  provjerava da li se nizovi preklapaju.
- `subtractPressureGradient` **nije** vektoriziran ("evolution of base is not affine"). Petlja piše u
  u, v i w, pa kompajler ne može dokazati da ti upisi ne mijenjaju pokazivače unutar `Field3D`.
- T4/T5: `i` je najunutrašnja petlja u sva tri jezgra, pa se redoslijed petlji ne mijenja.

### M4-007: T12 `restrict` u jezgrima projekcije: ZADRŽATI

- **Izmjena:** unutrašnja petlja svakog jezgra (divergencija, Jacobi, gradijent) je izdvojena u
  funkciju po redu. Parametri te funkcije su `SMOKE_RESTRICT` pokazivači (`Solver/src/Restrict.h`).
  Prvi pokušaj, `restrict` na lokalnim pokazivačima, g++ je ignorisao: izvještaj se nije promijenio.
- **Profil poslije izmjene:** sve tri petlje su vektorizirane, i to bez provjere preklapanja.
- **Tačnost:** 43/43 testa; `--verify` daje bit po bit isto.
- **Mjerenje:** osnova je M4-006 (`b01216e`). Za 32³ do 96³ su 3 runde, za 128³ 5 rundi (s 3 runde
  presuda je bila "mixed", pa je 128³ ponovljena).

| Mreža | Projekcija: osnova / nova (ms) | Projekcija S / Δ | Jacobi iter. S | Cijeli korak S / Δ | Presude (proj. / Jacobi / korak) |
| :--- | :--- | :--- | ---: | :--- | :--- |
| 32³ | 0.681 / 0.558 | 1.220x / 18.0% | 1.178x | 1.064x / 6.0% | brže / brže / brže |
| 64³ | 5.402 / 4.709 | 1.147x / 12.8% | 1.109x | 1.062x / 5.8% | brže / brže / šum |
| 96³ | 25.828 / 17.533 | 1.473x / 32.1% | 1.110x | 1.022x / 2.2% | brže / šum / šum |
| 128³ | 59.585 / 56.099 | 1.062x / 5.9% | 1.049x | 1.024x / 2.4% | šum / šum / šum (brže u svih 5 rundi) |

- **96³:** S = 1.47 za projekciju je vjerovatno precijenjen. Osnova na 96³ je bučna (inače je
  oko 19 do 22 ms), a pouzdaniji je S Jacobi iteracije od 1.11.
- **128³:** polja ne staju u L3, pa je jezgro ograničeno memorijom. Uklanjanje provjere preklapanja
  tamo ne pomaže pouzdano, a usporenja nema.
- **Odluka:** zadržati. Na 32³ i 64³ je ubrzanje jasno i ponovljivo (Jacobi 1.11 do 1.18x).
  Oznake u CSV-u: `PC2-20261109-M4-007-*`.
- **Razlika od M4-001 na PC-1:** tamo je ista ideja odbačena po starom pravilu šuma, a i AppleClang
  je kod već vektorizirao bez nje. Na g++ je `restrict` na parametrima ono što omogućava
  vektorizaciju gradijenta i uklanja provjeru preklapanja.

### M4-008: T8 `#pragma omp simd` u jezgrima projekcije: NIJE PRIMIJENJENO (isti vektorski kod)

- **Hipoteza:** `#pragma omp simd` (uz `-fopenmp-simd`, bez niti) na tri petlje po redu bi mogao
  dati bolju vektorizaciju.
- **Provjera bez mjerenja vremena:** `Projection.cpp` je preveden s pragmom i bez nje (`g++ -O3 -S`).
  Obje verzije imaju **isti broj svake vektorske instrukcije** (14 `addps`, 20 `subps`, 8 `mulps`,
  2 `divps`, 32 `movups`, 5 `movlps`, 3 `shufps`, 1 `movaps`), uz isti izvještaj vektorizacije
  (16-bajtni vektori, unroll 4). Razlikuje se samo raspored registara u pripremi izvan petlje.
- **Odluka:** ne primjenjivati. Poslije M4-007 kompajler već zna da smije vektorizirati, pa pragma
  ne donosi ništa, a traži dodatnu opciju kompajlera. Vrijeme nije mjereno, jer isti kod petlje ne
  može dati drugačije vrijeme.
- **Zapažanje za kasnije:** Jacobi dijeli sa 6 (`divps`). Množenje sa `1/6` je brže, ali mijenja
  zaokruživanje (rezultat više nije bit po bit isti). Kandidat je za M4b, uz `--verify` s pragom.

### M4-009: T15/T16 AVX2 po fajlu za Jacobi, s provjerom procesora: ZADRŽATI

- **Izmjena:**
  - Tijelo Jacobi petlje je u `Solver/src/stages/JacobiRows.inc`. Prevodi se dvaput: u
    `Projection.cpp` sa zadanim opcijama i u `Projection_avx2.cpp` sa `-mavx2` (samo taj fajl, T16).
  - `jacobiIteration` pri izvršavanju bira AVX2 kopiju ako `avx2Supported()`
    (`Solver/src/CpuFeatures.cpp`, T15, iste provjere kao `avx2_supported()` iz laba) vrati true.
    Inače koristi zadanu kopiju (rezervna putanja).
  - CMake opcija `SMOKE_ENABLE_AVX2` (zadano ON) radi samo na x86. U B0 gradnji je isključena.
- **Zamka koju dizajn izbjegava:** AVX2 fajl ne uključuje zajedničke inline funkcije (`Field3D`).
  Inače bi linker mogao zadržati AVX2 kopiju za cijeli program, pa bi se program srušio na procesoru
  bez AVX2.
- **Profil:** AVX2 kopija je vektorizirana s 32-bajtnim vektorima (8 floatova, unroll 8), a ostatak
  reda sa 16-bajtnim. Nema FMA instrukcija (`-mavx2` ne uključuje FMA), pa je aritmetika ista.
- **Tačnost:**
  - novi test `jacobi_avx2_and_scalar_builds_are_bit_identical` (nx = 13, pokriva i ostatak reda)
    potvrđuje da su AVX2, skalarna i automatski izabrana putanja bit po bit iste;
  - 44/44 testa; `--verify` daje bit po bit isto.
- **Mjerenje:** osnova je M4-008 (`f1f7149`), 3 runde.

| Mreža | Jacobi iter.: osnova / nova (ms) | Jacobi S | Projekcija S / Δ | Cijeli korak S / Δ | Presude (Jacobi / proj. / korak) |
| :--- | :--- | ---: | :--- | :--- | :--- |
| 32³ | 0.01281 / 0.00934 | 1.372x | 1.337x / 25.2% | 1.061x / 5.7% | brže / brže / brže |
| 64³ | 0.1063 / 0.0774 | 1.375x | 1.340x / 25.4% | 1.074x / 6.9% | brže / brže / brže |
| 96³ | 0.3729 / 0.2487 | 1.500x | 1.376x / 27.3% | 1.152x / 13.2% | brže / brže / šum |
| 128³ | 1.2816 / 1.1512 | 1.113x | 1.101x / 9.2% | 1.038x / 3.7% | brže / brže / brže |

- **Tumačenje:**
  - Na 32³ do 96³ Jacobi je 1.37 do 1.50x brži, a ne 2x, iako je vektor dvostruko širi. Dio
    vremena odlazi na čitanja iz memorije (6 susjeda, od kojih su `i±1` neporavnata) i na
    `setBoundary` poslije svake iteracije.
  - Na 128³ je dobitak 1.11x. Polja tamo ne staju u L3, pa računanje više nije usko grlo. E se ne
    računa dok se ne provjeri kalibracija (vidi uvod odjeljka 6).
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-009-*`.

### `smoke_lab`: poređenje verzija jednog jezgra (od 2026-11-09)

`Solver/build/smoke_lab` pokazuje verzije jezgra jednu do druge, po uzoru na primjer iz laba
(`BenchmarkRunner::run()`, `measure()`, `check_vector`).
- Svaka verzija je zasebna funkcija i prvo se provjerava prema verziji 1, bit po bit.
- Zatim se mjeri u 3 naizmjenične runde, svaka sa 1 zagrijavanjem i 10 mjerenja.
- Jezgra (`--kernel jacobi|advekcija|sve`, zadano sve):
  - **Jacobi:** jedno mjerenje je 40 Jacobi iteracija; verzije M3 bez vektorizacije, M3 auto, M4-007,
    M4-009, M4-010.
  - **Advekcija** (dodano poslije M4-014): jedno mjerenje je 5 advekcija (u, v, w, gustina, temperatura),
    kao u jednom koraku. Verzije: M3 kod bez vektorizacije, M3 kod sa zadanim oznakama (g++ ga ne
    vektorizira, pa je isto kao verzija 1), vektorizirani SSE kod (M4-011 do M4-013) i AVX2 po fajlu
    (M4-014). M3 kod je sačuvan u `Solver/lab/AdvectionM3.inc`. Verzija 5 (od M4-017) je spojena
    advekcija (`advectFields`, 3 + 2 polja), kao u solveru.
  - **Demonstracione verzije (dodano uz `smoke_demo`)**, nisu dio solvera: ručno odmotan M3 Jacobi
    (4 ćelije po prolazu, bez vektorizacije; tehnika T3, `lab/JacobiM3.inc`) i M3 advekcija na AoS
    rasporedu (`struct` sa u, v, w, gustinom i temperaturom po ćeliji; `lab/advection_aos.cpp`) kao
    poređenje sa SoA rasporedom koji solver koristi od M0. Obje daju bit po bit isti rezultat. Brojevi iz
    kratkih proba nisu mjerenje po D10 i ovdje se ne upisuju.
- Ispisuje medijan, minimum, raspon rundi, S prema verziji 1 i poboljšanje prema verziji navedenoj u
  zagradi (obično prethodnoj; AoS se poredi sa M3 SoA kodom sa istim oznakama).
- `smoke_demo` (`Solver/demo`) koristi iste tablice i ispred njih mjeri cijelu simulaciju: Neoptimizirana
  verzija (M3 kod iz `73ceb9e`, bez vektorizacije), M3 sa zadanim oznakama i Optimizirana verzija (M4),
  uz provjeru da je gustina na kraju bit po bit ista.
- Mjeri samo jezgro (bez `setBoundary`), pa je dopuna ovom dnevniku, a ne zamjena za mjerenje cijelog
  koraka.

### M4-010: T9 ručne AVX2 intrinsics za Jacobi: NE KORISTITI U SOLVERU (bez dobitka prema M4-009)

- **Izmjena:** `jacobiSlabAvx2Intrinsics` u `Projection_avx2.cpp` koristi `_mm256_loadu_ps`,
  `_mm256_add_ps`, `_mm256_div_ps`, a ostatak reda radi skalarno. Šest susjeda se sabira istim
  redoslijedom kao u skalarnom kodu, bez FMA, pa je rezultat bit po bit isti (dodano u test
  `jacobi_avx2_and_scalar_builds_are_bit_identical`).
- **Dostupnost:** `KernelIsa::Avx2Intrinsics`; `KernelIsa::Auto` ga **ne** bira.
- **Mjerenje (`smoke_lab`, PC-2, 3 runde, jezgro bez `setBoundary`):**

| Mreža | AVX2 po fajlu (M4-009) ms | AVX2 intrinsics ms | prema M4-009 | raspon rundi (M4-009 / intr.) |
| :--- | ---: | ---: | ---: | :--- |
| 32³ | 0.322 | 0.311 | +3.3% | 0.006 / 0.008 |
| 64³ | 2.566 | 2.563 | +0.1% | 0.519 / 0.117 |
| 96³ | 11.197 | 11.084 | +1.0% | 0.944 / 1.496 |
| 128³ | 42.596 | 42.464 | +0.3% | 2.895 / 2.948 |

- **Tumačenje:** g++ iz istog C++ koda (M4-009) već pravi jednako dobar AVX2 kod: 8 floatova,
  neporavnata učitavanja, unroll 8. Razlika je unutar raspona rundi, osim možda na 32³ (+3%).
- **Odluka:** solver ostaje na M4-009 (jednostavniji kod, jedan izvor za obje putanje). Intrinsics
  verzija ostaje samo za demonstraciju u `smoke_lab` (verzija 5) i za test tačnosti. Put kroz solver
  se nije promijenio, pa cijeli korak nije ponovo mjeren.
- Za poređenje, ukupno na Jacobi jezgru prema M3 kodu bez vektorizacije: **3.7x (32³), 3.9x (64³),
  2.9x (96³), 2.0x (128³)** (verzija 4 u `smoke_lab`).

### Profil kompajlera za advekciju na PC-2 (T7)

- Prije M4-011 unutrašnja petlja `advectScalar` nije vektorizirana: "unsupported control flow in
  loop". Uzrok je `clampToBox`, čiji ternarni operatori postaju skokovi.
- Poslije M4-011 grananja nema, ali ostaje prepreka "evolution of base is not affine", isto kao
  ranije kod gradijenta (aliasing kroz `Field3D`). Sljedeći korak je zato T12.
- Iza toga ostaje treća prepreka: trilinearna interpolacija čita sa adresa koje zavise od brzine
  (gather, T14 u labu).

### M4-011: T10 clamp bez grananja u advekciji: ZADRŽATI

- **Izmjena:** `clampToBox` (`Solver/src/stages/Interpolation.h`) je sada
  `std::min(std::max(x, lo), hi)` (`minss`/`maxss`), umjesto `x < lo ? lo : (x > hi ? hi : x)`.
  Rezultat je isti za svaki ulaz, uključujući NaN.
- **Tačnost:** 44/44 testa; `--verify` daje bit po bit isto.
- **Mjerenje:** osnova je `31ad2f8`, 3 runde.

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.619 / 0.613 | 1.009x | 0.520 / 0.512 | 1.016x | 1.021x | brže / šum / brže |
| 64³ | 5.270 / 5.087 | 1.036x | 3.779 / 3.675 | 1.028x | 1.015x | brže / brže / šum |
| 96³ | 18.300 / 18.862 | 0.970x | 13.680 / 12.362 | 1.107x | 1.005x | sporije / šum / šum |
| 128³ | 42.266 / 41.195 | 1.026x | 28.948 / 28.228 | 1.026x | 1.008x | brže / brže / šum |

- **Tumačenje:** dobitak je mali (1 do 3.5%), jer petlja još nije vektorizirana; uklonjeno je samo
  grananje. Granice su rijetko dostignute, pa je grananje i inače bilo dobro predvidivo. 96³ je i
  ovdje nekonzistentna (vidi uvod odjeljka 6).
- **Odluka:** zadržati. Ovo je preduslov za vektorizaciju, uz mali dobitak i bez promjene rezultata.
  Oznake u CSV-u: `PC2-20261109-M4-011-*`.

### M4-012: T12 `restrict` u advekciji: ZADRŽATI (preduslov, bez ubrzanja)

- **Izmjena:** unutrašnja petlja advekcije je funkcija po redu `advectRow` sa `SMOKE_RESTRICT`
  parametrima (`Solver/src/stages/AdvectionRows.inc`). Trilinearna interpolacija čita sirov pokazivač
  (`sampleTrilinear(const float*, sJ, sK, x, y, z)` u `Interpolation.h`), istim redom računa kao M1 oblik.
  `src` smije biti isti niz kao `u`, `v` ili `w` (`advectVelocity`), jer se oni samo čitaju.
- **Tačnost:** 45/45 testova (novi test: sirovi oblik interpolacije je bit po bit isti kao M1 oblik);
  `--verify` daje bit po bit isto.
- **Mjerenje:** osnova je `b860c02`; jedna zajednička sesija za M4-012, M4-013 i M4-014 (4 programa,
  3 rotirane runde).

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.618 / 0.610 | 1.012x | 0.537 / 0.513 | 1.046x | 1.020x | šum / brže / šum |
| 64³ | 5.113 / 5.106 | 1.002x | 3.723 / 3.741 | 0.995x | 0.995x | šum / šum / šum |
| 96³ | 17.832 / 17.694 | 1.008x | 12.397 / 12.273 | 1.010x | 1.029x | šum / šum / šum |
| 128³ | 41.414 / 41.193 | 1.005x | 28.469 / 28.020 | 1.016x | 1.009x | šum / brže / šum |

- **Tumačenje:** kao i kod M4-002 na PC-1, `restrict` sam ne mijenja ništa: g++ i dalje ne vektorizira
  petlju ("data ref analysis failed"). Razlike su u šumu.
- **Odluka:** zadržati, jer je preduslov za M4-013. Oznake u CSV-u: `PC2-20261109-M4-012-*`.

### M4-013: vektorizacija advekcije (32-bitni indeks, red van linije): ZADRŽATI

- **Izmjena:** dvije stvari, i nijedna sama nije dovoljna (provjereno sa `-fopt-info-vec`):
  1. osam čitanja u `sampleTrilinear` koristi `int` indeks `c = i0 + sj*j0 + sk*k0` i `f[c + offset]`
     umjesto 64-bitne aritmetike pokazivača. Adrese su iste, pa je i rezultat isti. Uslov je manje od
     2^31 floatova po polju (`advectScalar` to provjerava sa `assert`).
  2. `advectRow` ostaje zasebna funkcija (`SMOKE_NOINLINE`, `Restrict.h`). Kad je g++ ugradi u petlju po
     redovima, `restrict` obećanja više ne pokrivaju čitanja koja zavise od brzine, pa odustane.
- **Šta kompajler napravi:** petlja je vektorizirana u zadanoj gradnji (SSE, 4 floata; 17 `mulps` u
  `Advection.cpp.obj`). Osam čitanja je "oponašani gather" (`pextrd`/`movss`/`insertps`), a clamp, težine
  i množenja su vektorski. `vgatherdps` g++ ne koristi.
- **Tačnost:** 45/45 testova; `--verify` daje bit po bit isto.
- **Mjerenje:** osnova je M4-012, ista sesija.

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.610 / 0.465 | 1.314x | 0.513 / 0.373 | 1.373x | 1.186x | brže / brže / brže |
| 64³ | 5.106 / 3.660 | 1.395x | 3.741 / 2.638 | 1.418x | 1.250x | brže / brže / brže |
| 96³ | 17.694 / 12.296 | 1.439x | 12.273 / 8.640 | 1.421x | 1.205x | brže / brže / brže |
| 128³ | 41.193 / 28.796 | 1.431x | 28.020 / 19.652 | 1.426x | 1.179x | brže / brže / brže |

- **Tumačenje:** advekcija je 1.31 do 1.44x brža, na svim mrežama i u svakoj rundi. Iako su čitanja
  pojedinačna, račun koordinata, clampa i težina (oko 30 operacija po ćeliji) sada radi na 4 ćelije
  odjednom. Dobitak ne pada na 128³, pa advekcija nije ograničena memorijom kao Jacobi.
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-013-*`.

### M4-014: T15/T16 AVX2 po fajlu za advekciju, s provjerom procesora: ZADRŽATI

- **Izmjena:** isti kod (`AdvectionRows.inc`) se gradi još jednom sa `-mavx2` u
  `Solver/src/stages/Advection_avx2.cpp`; `advectScalar` bira tu verziju kad `avx2Supported()` vrati true
  (`KernelIsa`, kao kod Jacobija u M4-009). Pomoćne funkcije u `Interpolation.h` su `static inline`, a
  `std::min`/`std::max` su zamijenjeni sa `minOf`/`maxOf` (napisani isto kao u standardnoj biblioteci).
  Inače bi linker mogao cijelom programu dati AVX2 kopiju, i program bi se rušio bez AVX2.
- **Šta kompajler napravi:** 8 floatova odjednom (17 `vmulps` na `ymm` registrima). Čitanja su i dalje
  oponašani gather (`vpextrd`/`vmovss`/`vinsertps`), bez FMA.
- **Tačnost:** 46/46 testova (novi test: AVX2 i skalarna advekcija su bit po bit iste, i kad je `src`
  isti niz kao `u`); `--verify` daje bit po bit isto.
- **Mjerenje:** osnova je M4-013, ista sesija.

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.465 / 0.323 | 1.441x | 0.373 / 0.280 | 1.332x | 1.180x | brže / brže / brže |
| 64³ | 3.660 / 2.365 | 1.548x | 2.638 / 1.767 | 1.493x | 1.224x | brže / brže / brže |
| 96³ | 12.296 / 7.972 | 1.542x | 8.640 / 5.779 | 1.495x | 1.133x | brže / brže / brže |
| 128³ | 28.796 / 18.576 | 1.550x | 19.652 / 12.844 | 1.530x | 1.162x | brže / brže / brže |

- **Ukupno M4-012 do M4-014** prema `b860c02`: advekcija brzine 1.91 do 2.24x, advekcija skalara 1.91 do
  2.22x, cijeli korak 1.38 do 1.52x (sve presude "brže"). Projekcija se nije mijenjala (šum).
- **Tumačenje:** 8 umjesto 4 floata daje još 1.33 do 1.55x, iako čitanja ostaju pojedinačna. Projekcija
  je sada najveći dio koraka na svim mrežama (na 128³ oko 50%).
- **Moguće dalje:** ručni `_mm256_i32gather_ps` (T9/T14) da se provjeri da li pravi gather pomaže na Zen 3;
  nije izmjereno.
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-014-*`.

### M4-015: fuzija jezgara, advekcija brzine u jednom prolazu (nivo 2, M4b): ZADRŽATI

- **Odluka o opsegu:** D11 (PLAN.md). Preostali mali koraci nivoa 1 se ne rade; od nivoa 2 uzima se samo
  fuzija u advekciji, jer ne zavisi od procesora i ne mijenja rezultat.
- **Hipoteza:** u, v i w se advektuju istom (starom) brzinom, pa sve tri komponente imaju isti trag unazad.
  Ako se trag, clamp, indeks ćelije i 6 težina računaju jednom po ćeliji (umjesto tri puta), a u, v, w
  čitaju jednom, advekcija brzine treba biti primjetno brža. Interpolacija (8 čitanja po polju) ostaje.
- **Izmjena:** nova funkcija `advectFields` (`Solver/src/stages/Stages.h`, `Advection.cpp`) za 1 do 3 polja,
  s redom `advectRow3` u `AdvectionRows.inc`; `advectVelocity` je poziva jednom. `advectScalar` je sada
  `advectFields` sa jednim poljem.
- **Tačnost:** svako polje koristi iste x, y, z i isti `sampleTrilinear`, pa je bit po bit isto. Novi test
  `fused_advection_is_bit_identical_to_separate_calls` (skalarna i AVX2 gradnja); 47/47; `--verify` bit po
  bit isto.
- **Mjerenje:** osnova je `dfa2107`; jedna zajednička sesija za B0, B1, `dfa2107`, M4-015, M4-016 i M4-017
  (6 programa, 3 rotirane runde).

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.311 / 0.229 | 1.357x | 0.267 / 0.273 | 0.976x | 1.070x | brže / šum / brže |
| 64³ | 2.305 / 1.866 | 1.235x | 1.693 / 1.711 | 0.989x | 1.002x | brže / šum / šum |
| 96³ | 7.947 / 6.525 | 1.218x | 5.557 / 5.471 | 1.016x | 0.985x | brže / šum / šum |
| 128³ | 18.447 / 15.040 | 1.227x | 12.600 / 12.523 | 1.006x | 1.059x | brže / šum / brže |

- **Tumačenje:** advekcija brzine je 1.22 do 1.36x brža u svakoj rundi. Cijeli korak je ponegdje u šumu,
  jer projekcija na PC-2 jako varira (vidi uvod odjeljka 6).
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-015-*`.

### M4-016: fuzija jezgara, gustina i temperatura u jednom prolazu: ZADRŽATI

- **Izmjena:** `advectScalars` advektuje gustinu i temperaturu jednim pozivom `advectFields` (`advectRow2`);
  oba `setBoundary` idu poslije. Rezultat je bit po bit isti (isti test; 47/47; `--verify`).
- **Mjerenje:** osnova je M4-015, ista sesija.

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.229 / 0.231 | 0.994x | 0.273 / 0.205 | 1.331x | 1.065x | šum / brže / brže |
| 64³ | 1.866 / 1.843 | 1.012x | 1.711 / 1.502 | 1.139x | 1.090x | šum / brže / šum |
| 96³ | 6.525 / 6.945 | 0.940x | 5.471 / 5.270 | 1.038x | 0.874x | šum / šum / šum |
| 128³ | 15.040 / 14.930 | 1.007x | 12.523 / 11.825 | 1.059x | 1.006x | šum / brže / šum |

- **Tumačenje:** advekcija skalara je 1.06 do 1.33x brža (96³ u šumu). Dobitak je manji nego kod brzine:
  dijele se samo 2 polja. Na AVX2 gradnji g++ je spojene petlje sam suzio na 4 floata (vidi M4-017).
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-016-*`.

### M4-017: `-fvect-cost-model=unlimited` samo za `Advection_avx2.cpp`: ZADRŽATI

- **Uzrok:** `-fopt-info-vec` pokazuje da g++ za `advectRow2`/`advectRow3` u AVX2 fajlu bira vektore od
  16 bajta (4 floata) zbog svoje procjene cijene (oponašani gather). Sa `unlimited` bira 32 bajta (8 floatova).
- **Izmjena:** opcija u `Solver/CMakeLists.txt`, samo za g++ i samo za taj fajl. Ista aritmetika, bit po bit
  isto (47/47; `--verify`). Na drugim kompajlerima i u gradnji bez AVX2 nema efekta.
- **Mjerenje:** osnova je M4-016, ista sesija.

| Mreža | Adv. brzine: osnova / nova (ms) | S | Adv. skalara: osnova / nova (ms) | S | Cijeli korak S | Presude (brzina / skalari / korak) |
| :--- | :--- | ---: | :--- | ---: | ---: | :--- |
| 32³ | 0.231 / 0.219 | 1.052x | 0.205 / 0.184 | 1.116x | 1.030x | brže / brže / brže |
| 64³ | 1.843 / 1.751 | 1.053x | 1.502 / 1.332 | 1.128x | 1.026x | brže / brže / brže |
| 96³ | 6.945 / 6.174 | 1.125x | 5.270 / 4.528 | 1.164x | 1.176x | brže / brže / šum |
| 128³ | 14.930 / 14.607 | 1.022x | 11.825 / 10.387 | 1.138x | 1.016x | šum / brže / šum |

- **Tumačenje:** procjena kompajlera ovdje nije bila tačna; 8 floatova je brže na svim mrežama.
- **Ukupno M4-015 do M4-017** prema `dfa2107`: advekcija brzine 1.26 do 1.42x, advekcija skalara 1.21 do
  1.45x, cijeli korak 1.08 do 1.17x (96³: šum).
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-017-*`. Verzija 5 u `smoke_lab --kernel advekcija`
  pokazuje spojenu advekciju.

### Profil kompajlera za sile na PC-2 (T7)

- Poslije M4-017 sile su u `smoke_demo` bile ubrzane samo oko 1.1x prema M3 i bile su oko 24% koraka na 64³.
  `-fopt-info-vec` za `Forces.cpp`: uzgon je vektoriziran, a **obje petlje vorticity confinementa nisu**.
- Uzroci: (1) `std::sqrt` bez `-fno-math-errno` ostavlja poziv biblioteke (zbog `errno`); (2) "evolution of
  base is not affine" (preklapanje kroz `Field3D`, kao ranije kod projekcije i advekcije); (3) "unsupported
  control flow": `?:` koji bira djelitelja (`|grad| > 0 ? |grad| : 1`) g++ ostavlja kao skok.

### M4-018: `-fno-math-errno` za `Forces.cpp`: ZADRŽATI (preduslov, bez ubrzanja)

- **Izmjena:** opcija u `Solver/CMakeLists.txt`, samo za `Forces.cpp` i `Forces_avx2.cpp`, samo g++/Clang.
  Poziva `sqrt` u objektu više nema. Rezultat se ne mijenja: `sqrt` nenegativnog broja je tačan po IEEE 754,
  a opcija samo izostavlja postavljanje `errno` za negativan ulaz. Nije dio opcija `-ffast-math` koje mijenjaju
  vrijednosti (odluka D12).
- **Tačnost:** 47/47; `--verify` bit po bit isto.
- **Mjerenje:** osnova je `e9c2fa4`; jedna zajednička sesija za B0, B1, `e9c2fa4`, M4-018, M4-019 i M4-020
  (6 programa, 3 rotirane runde).

| Mreža | Sile: osnova / nova (ms) | S | Cijeli korak S | Presude (sile / korak) |
| :--- | :--- | ---: | ---: | :--- |
| 32³ | 0.220 / 0.224 | 0.980x | 0.985x | sporije / sporije |
| 64³ | 1.888 / 1.904 | 0.992x | 1.003x | šum / šum |
| 96³ | 10.292 / 10.530 | 0.977x | 0.955x | šum / šum |
| 128³ | 17.445 / 17.023 | 1.025x | 1.018x | šum / šum |

- **Tumačenje:** sam za sebe ne pomaže (petlje i dalje nisu vektorizirane); na 32³ je 2% sporije.
- **Odluka:** zadržati kao preduslov za M4-019. Oznake u CSV-u: `PC2-20261109-M4-018-*`.

### M4-019: T12 `restrict` + maska bez skoka u vorticity confinementu: ZADRŽATI

- **Izmjena:** obje petlje su funkcije po redu sa `SMOKE_RESTRICT` (`Solver/src/stages/ForcesRows.inc`,
  `vorticityRow` i `confinementRow`), kao kod projekcije (M4-007). Djelitelj je napisan kao aritmetička maska
  `p*|grad| + (!p)*1` (`p = |grad| > 0`), što je tačno `|grad|` ili tačno 1, isto kao `?:` iz M4-003/M4-006.
  Oblik sa `static_cast<float>(p)` i `1 - p` g++ 16 opet ne vektorizira, pa je izabran ovaj.
- **Šta kompajler napravi:** obje petlje vektorizirane (SSE, 4 floata).
- **Tačnost:** novi test `vorticity_row_kernels_are_bit_identical_to_the_m4_006_form` (stari oblik sa
  `Field3D::at` je u testu kao referenca; uključuje dio s nultom brzinom, gdje je djelitelj 1); 48/48;
  `--verify` bit po bit isto.
- **Mjerenje:** osnova je M4-018, ista sesija.

| Mreža | Sile: osnova / nova (ms) | S | Cijeli korak S | Presude (sile / korak) |
| :--- | :--- | ---: | ---: | :--- |
| 32³ | 0.224 / 0.101 | 2.221x | 1.136x | brže / brže |
| 64³ | 1.904 / 0.855 | 2.226x | 1.146x | brže / brže |
| 96³ | 10.530 / 4.331 | 2.431x | 1.256x | brže / brže |
| 128³ | 17.023 / 10.136 | 1.679x | 1.090x | brže / brže |

- **Tumačenje:** sile su 1.7 do 2.4x brže u svakoj rundi, cijeli korak 1.09 do 1.26x. Na 128³ manje, jer
  dva prolaza kroz 7 polja postaju ograničena memorijom.
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-019-*`.

### M4-020: T15/T16 AVX2 po fajlu za vorticity confinement: ZADRŽATI

- **Izmjena:** isti `ForcesRows.inc` se gradi i sa `-mavx2` u `Solver/src/stages/Forces_avx2.cpp`;
  `applyVorticityConfinement` bira tu verziju kad `avx2Supported()` vrati true (sada ima `KernelIsa` i vraća
  `bool`, kao `jacobiIteration`). 8 floatova odjednom (`vsqrtps` na `ymm`), bez FMA.
- **Tačnost:** isti test za Scalar, Avx2 i Auto; 48/48; `--verify` bit po bit isto; gradnja bez AVX2 48/48 i
  bit po bit isto.
- **Mjerenje:** osnova je M4-019, ista sesija.

| Mreža | Sile: osnova / nova (ms) | S | Cijeli korak S | Presude (sile / korak) |
| :--- | :--- | ---: | ---: | :--- |
| 32³ | 0.101 / 0.073 | 1.381x | 1.030x | brže / brže |
| 64³ | 0.855 / 0.676 | 1.265x | 1.018x | brže / šum |
| 96³ | 4.331 / 3.715 | 1.166x | 1.073x | šum / brže |
| 128³ | 10.136 / 9.591 | 1.057x | 1.003x | brže / šum |

- **Ukupno M4-018 do M4-020** prema `e9c2fa4`: sile 1.82 do 3.01x, cijeli korak 1.11 do 1.29x (sve "brže").
- **Odluka:** zadržati. Oznake u CSV-u: `PC2-20261109-M4-020-*`.

---

## 7. Zbir M4 na PC-2 (2026-11-09)

Konačna verzija M4 (M4-020) prema osnovama B0 i B1 iz M3 (`73ceb9e`), ista sesija kao M4-018 do M4-020
(3 rotirane runde, 100 koraka, 10 zagrijavanja, 40 Jacobi iteracija). Ćelija: **S prema B0 / S prema B1**.
Rezultat je bit po bit isti kao PC-2 referenca (`serial_64_100steps_pc2.bin`), u AVX2 gradnji i u gradnji
bez AVX2 (`-DSMOKE_ENABLE_AVX2=OFF`, 48/48 testova).

| Faza | 32³ | 64³ | 96³ | 128³ |
| :--- | ---: | ---: | ---: | ---: |
| izvori | 1.81x / 1.36x | 1.59x / 1.36x | 1.67x / 1.57x | 1.10x / 1.04x |
| sile (uzgon, vorticity) | 3.91x / 3.68x | 3.64x / 3.47x | 4.70x / 3.00x | 2.24x / 2.15x |
| advekcija brzine | 2.80x / 2.81x | 2.95x / 2.96x | 3.11x / 2.92x | 2.89x / 2.88x |
| projekcija | 3.32x / 1.66x | 3.48x / 1.63x | 3.03x / 1.54x | 1.88x / 1.13x |
| advekcija skalara | 2.63x / 2.65x | 2.81x / 2.81x | 2.55x / 2.57x | 2.77x / 2.77x |
| **cijeli korak** | **3.08x / 2.34x** | **3.22x / 2.35x** | **3.24x / 2.33x** | **2.23x / 1.77x** |

Sve presude za cijeli korak i za sile su "brže" (D10). Prethodni zbir (poslije M4-017, sesija M4-015 do
M4-017) bio je 1.99 do 2.68x prema B0 i 1.60 do 2.02x prema B1; njegovi redovi u CSV-u ostaju
(`PC2-20261109-M4-SUM-*`).

**Šta je donijelo ubrzanje (po fazama):**
- **Advekcija (oko 2.8x):** clamp bez grananja (M4-011), `restrict` (M4-012), 32-bitni indeks i red van
  linije, pa je petlja vektorizirana (M4-013), AVX2 po fajlu (M4-014) i fuzija (M4-015 do M4-017).
  Sve osim M4-014 i M4-017 vrijedi i bez AVX2.
- **Projekcija (3.0 do 3.5x prema B0, 1.5 do 1.7x prema B1; na 128³ manje):** auto-vektorizacija iz M3 (B1),
  `restrict` (M4-007) i AVX2 po fajlu (M4-009). Na 128³ Jacobi je ograničen memorijom, pa SIMD daje manje.
- **Sile (2.2 do 4.7x):** vorticity confinement bez grananja (M4-003, M4-006), `-fno-math-errno` (M4-018),
  `restrict` i maska, pa su obje petlje vektorizirane (M4-019), AVX2 po fajlu (M4-020).

**Ograničenja:**
- Na 128³ projekcija je sada oko 59% koraka. Dalji dobitak traži manje prolaza kroz memoriju ili manje
  iteracija (vremensko blokiranje, red-black GS, multigrid), što D11 ostavlja za kasnije, jer je teže ili
  mijenja rezultat.
- Brojevi vrijede za PC-2. Na računaru bez AVX2 otpadaju doprinosi M4-009, M4-014, M4-017 i M4-020; ostalo
  ostaje. Na PC-1 (Mac, ARM) M4 nije ponovo mjeren.
- E (efikasnost memorije) nije izračunat: kalibracija na PC-2 daje nevjerovatnih ~107 GB/s (odjeljak 6), pa
  zaključci stoje samo na S i Δ. (Kalibracija je ispravljena 2026-11-11 i E je izračunat za Jacobi, odjeljak 8.)
- Oznake u CSV-u: `PC2-20261109-M4-SUM2-B0-*` i `PC2-20261109-M4-SUM2-B1-*`.

---

## 8. Kalibracija memorije i E na PC-2 (2026-11-11, M4d / P0)

Ovo **nije izmjena brzine solvera** (kod solvera je isti kao `c9dca43`), nego ispravka mjernog alata. Puno
objašnjenje, tabela hardvera i postupak su u [PROFILE.md](PROFILE.md), odjeljci 1 i 2.

- **Greška:** `measureMemoryTriad` je 6 puta izvršavao `a = b + s·c` s nepromijenjenim `b` i `c`. Kompajler je
  ostavio jedan prolaz (potvrđeno u asembleru), a program je računao bajte za 6, pa je rezultat bio 6 puta
  prevelik (88 do 107 GB/s).
- **Ispravka:** nizovi rotiraju uloge (svaki prolaz čita ono što je prethodni upisao), jezgro je u funkciji
  `triadPass` koja se ne ugrađuje. `objdump -d` pokazuje petlju sa 6 poziva.
- **RAM:** 2 × 16 GiB DDR4 dvokanalno na **2400 MT/s** (XMP nije uključen). Teorijski maksimum je
  2 × 8 B × 2400·10⁶ = **38.4 GB/s**, a ne 51 GB/s kako je ranije pretpostavljeno.
- **Triad poslije ispravke:** 17.13, 18.49, 17.89, 18.07, 16.96 GB/s u 5 pokretanja; medijan **17.9 GB/s**
  (2 čitanja + 1 upis). S "write allocate" (3 čitanja + 1 upis, model) 23.8 GB/s. Oba ispod 38.4 GB/s.
- **Tačnost:** 48/48 testova; `--verify` prema `serial_64_100steps_pc2.bin` bit po bit isto.

**E za Jacobi iteraciju** (jedno pokretanje `smoke_bench`, 100 + 10 koraka, K = 40, triad u istoj sesiji
18.29 GB/s; računar nije bio umiren, nije protokol D10):

| Mreža | Jacobi iter. medijan / min (ms) | GB/s uz 12 B po ćeliji | E | GB/s uz 32 B po ćeliji (stari model) |
| :--- | :--- | ---: | ---: | ---: |
| 32³ | 0.00966 / 0.00947 | 40.7 | 2.23 | 108.5 |
| 64³ | 0.0738 / 0.0711 | 42.6 | 2.33 | 113.7 |
| 96³ | 0.287 / 0.240 | 37.0 | 2.02 | 98.7 |
| 128³ | 1.465 / 1.262 | 17.2 | 0.94 | 45.8 |

- 12 B po ćeliji: čitanje starog pritiska, čitanje divergencije, upis novog pritiska (isti dogovor kao triad).
  Model od 32 B (VERIFICATION.md, odjeljak 4.4) broji i šest susjeda koji su već u kešu.
- **Zaključak:** na 128³ je E ≈ 0.94 (po minimumu 1.09), dakle Jacobi radi na granici propusnosti memorije ovog
  računara. Na 32³ do 96³ je E oko 2, jer su polja u kešu. Ovo je u skladu s nalazom da SIMD na 128³ daje malo
  (M4-009: 1.11x).
- Vremena u ovoj tabeli su viša nego u odjeljku 7 (npr. 128³: 1.47 prema 1.11 ms), jer je računar bio u
  upotrebi; ne koristiti ih kao osnovu za S.
- Oznake u CSV-u: `PC2-20261111-CAL-*`, presuda `info`.

---

## 9. Trošak prepreka na PC-2 (2026-11-12, M-OBS / P4.4)

Ovo **nije optimizacija**, nego mjerenje koliko prepreke koštaju (EXECUTION_PLAN.md, P4.4), po protokolu D10.
Objašnjenje prepreka je u [OBSTACLES.md](OBSTACLES.md).

- Datum / autor / računar: 2026-11-12 / Ermin (Claude CLI) / PC-2
- Commit: `32f38a7` plus opcija `smoke_bench --obstacle` (kod solvera je isti kao `32f38a7`); gradnja od prije
  prepreka je `278a0c4`
- Hipoteza (D16): bez prepreka nema dodatnog posla, jer je u koraku samo jedan `if` po fazi izvan petlji; s
  preprekom je trošak srazmjeran broju ćelija u listama (površina predmeta), dakle mali prema cijelom koraku.
- Gradnja: Release, g++ 16.2.0, `-O3 -DNDEBUG`, AVX2 po fajlu (iste opcije kao u odjeljku 7). K = 40, jedna nit.
- Uslovi: računar **nije bio umiren** (u upotrebi tokom mjerenja), pa je šum veći nego u M4 sesijama. Triad u
  istoj sesiji: 17.9 GB/s.

**Varijante** (ista sesija, naizmjenično, redoslijed rotiran po rundi):

| Oznaka | Šta je |
| :--- | :--- |
| `pre` | `smoke_bench` izgrađen iz `278a0c4` (kod prije prepreka) |
| `none` | sadašnji kod, bez prepreka |
| `sphere` | sadašnji kod, `--obstacle sphere`: čvrsta kugla, središte (0.5, 0.5, 0.5), poluprečnik 0.15 kutije |
| `blanket` | sadašnji kod, `--obstacle blanket`: porozni sloj debeo 2 ćelije na visini 0.45, 0.7 × 0.7 kutije, σ = 20 1/s |

Ćelije se u `smoke_bench` označavaju formulom (ćelija pripada predmetu ako mu pripada njeno središte), bez mesha,
da scenarij bude isti u svakom pokretanju. Veličine lista:

| Mreža | Kugla: čvrstih | Kugla: graničnih čvrstih | Kugla: veza prema fluidu | Deka: poroznih |
| :--- | ---: | ---: | ---: | ---: |
| 32³ | 480 | 200 | 456 | 968 |
| 64³ | 3648 | 896 | 1704 | 3872 |
| 96³ | 12568 | 2088 | 3888 | 9248 |
| 128³ | 29464 | 3696 | 6960 | 16200 |

**Tačnost prije mjerenja:** 58/58 testova; `--verify` prema `serial_64_100steps_pc2.bin` bit po bit isto i za
`none` i za `pre`.

### Sesija A: sve mreže, 5 rundi, 100 koraka + 10 zagrijavanja

Cijeli korak, medijan medijana rundi (ms). Δ je negativan kad je varijanta sporija. Šum je raspon medijana rundi
osnove (D10).

| Mreža | `pre` | `none` | Δ `none` prema `pre` (presuda) | `sphere` | Δ prema `none` (presuda) | `blanket` | Δ prema `none` (presuda) | Šum osnove `none` |
| :--- | ---: | ---: | :--- | ---: | :--- | ---: | :--- | ---: |
| 32³ | 0.911 | 0.928 | −1.92% (šum) | 0.923 | +0.50% (šum) | 0.921 | +0.75% (šum) | 0.316 |
| 64³ | 7.444 | 7.435 | +0.12% (šum) | 7.710 | −3.69% (šum) | 7.533 | −1.32% (šum) | 0.507 |
| 96³ | 30.519 | 28.965 | +5.09% (šum) | 32.474 | −12.12% (šum) | 30.638 | −5.78% (šum) | 5.018 |
| 128³ | 100.478 | 101.421 | −0.94% (šum) | 101.227 | +0.19% (šum) | 101.805 | −0.38% (šum) | 5.709 |

Po fazama, presudu "sporije" (veće od šuma **i** sporije u svakoj rundi) dobili su samo:

| Mreža | Faza, varijanta | Osnova `none` (ms) | Varijanta (ms) | Δ |
| :--- | :--- | ---: | ---: | ---: |
| 64³ | izvor, `sphere` | 0.02195 | 0.02410 | −9.79% |
| 96³ | izvor, `sphere` | 0.07090 | 0.08130 | −14.67% |
| 128³ | izvor, `sphere` | 0.39310 | 0.46145 | −17.39% |
| 64³ | Jacobi iteracija, `sphere` | 0.073054 | 0.075791 | −3.75% |
| 96³ | advekcija skalara, `sphere` | 4.74405 | 4.92080 | −3.73% |

Sve ostale faze, sve faze s dekom i sve faze `none` prema `pre` su "šum".

### Sesija B: samo 64³, 7 rundi, 300 koraka + 10 zagrijavanja

Ponovljeno za mrežu na kojoj radi demo, s više uzoraka.

| Faza | `pre` (ms) | `none` (ms) | Δ prema `pre` | `sphere` (ms) | Δ prema `none` | `blanket` (ms) | Δ prema `none` |
| :--- | ---: | ---: | :--- | ---: | :--- | ---: | :--- |
| izvor | 0.02205 | 0.02190 | +0.68% (šum) | 0.02470 | −12.79% (**sporije**) | 0.02255 | −2.97% (šum) |
| sile | 0.70730 | 0.69345 | +1.96% (šum) | 0.72450 | −4.48% (šum) | 0.73670 | −6.24% (šum) |
| advekcija brzine | 1.80455 | 1.82475 | −1.12% (šum) | 1.83795 | −0.72% (šum) | 1.83935 | −0.80% (šum) |
| projekcija | 3.50530 | 3.39755 | +3.07% (šum) | 3.51845 | −3.56% (šum) | 3.45635 | −1.73% (šum) |
| advekcija skalara | 1.49825 | 1.49900 | −0.05% (šum) | 1.53230 | −2.22% (šum) | 1.51975 | −1.38% (šum) |
| Jacobi iteracija | 0.074894 | 0.074311 | +0.78% (šum) | 0.077074 | −3.72% (šum) | 0.074665 | −0.48% (šum) |
| **cijeli korak** | 7.68115 | 7.50865 | +2.25% (šum) | 7.77650 | −3.57% (šum) | 7.73225 | −2.98% (šum) |

Šum osnove `none` za cijeli korak u ovoj sesiji: 0.439 ms (5.9% koraka).

### Zaključak

- **Bez prepreka trošak nije mjerljiv.** `none` prema `pre` je "šum" u svakoj fazi, na svakoj mreži, u obje
  sesije, a rezultat je bit po bit isti. Prvi dio hipoteze stoji.
- **S preprekom trošak cijelog koraka nije dokazan po D10** (presuda "šum" na svim mrežama). Za kuglu na 64³ obje
  sesije daju sličnu procjenu, Δ oko −3.6% (−3.69% i −3.57%), ali je šum osnove 5.9 do 6.8% koraka, pa se to ne
  smije navoditi kao izmjeren trošak, nego kao gornja procjena reda veličine. Za deku je procjena −1.3% i −3.0%.
- **Dokazano sporije** je samo ono što radi direktno po listama čvrstih ćelija: brisanje dima u čvrstim ćelijama
  u fazi izvora (64³: oko +0.002 do +0.003 ms; 128³: +0.068 ms) i, u sesiji A, Jacobi iteracija s kuglom na 64³
  (+0.0027 ms po iteraciji). U apsolutnom iznosu to je ispod 0.1% koraka za izvor.
- 96³ je i ovdje bučna (šum 5 ms od 29 ms), kao u M4; brojevi za 96³ ne nose zaključak.
- **Nije izmjereno:** trošak pri tihom računaru; trošak po ćeliji liste (ns po graničnoj ćeliji); predmeti koji
  zauzimaju veći dio kutije; mesh iz `.obj` (voxelizacija se radi jednom, izvan koraka, i nije mjerena).
- **Odluka:** nema izmjene koda. Dizajn D16 (rijetke liste) ostaje. Oznake u CSV-u: `PC2-20261112-OBS-*`
  (sesija A) i `PC2-20261112-OBS64-*` (sesija B), presuda `info`.

Ponoviti mjerenje:

```
perf/run_rounds.sh OUT 5 pre=<stari>/smoke_bench.exe none=Solver/build/smoke_bench.exe \
    sphere=Solver/build/smoke_bench.exe,--obstacle,sphere blanket=Solver/build/smoke_bench.exe,--obstacle,blanket
perf/summarize_rounds.sh OUT pre none
perf/summarize_rounds.sh OUT none sphere blanket
```

---

## 10. Multigrid za pritisak na GPU-u, PC-1 (2026-12-23, G5 / D30)

### GPU-001: V-ciklus umjesto Jacobi i red-black SOR: ZADRŽATI (kao izbor)

**Zamijenjeno sa GPU-002 (odjeljak 11):** ova verzija je u sceni s tankim preprekama divergirala. Brojevi za multigrid ispod
vrijede za staru verziju.

- Datum / računar: 2026-12-23 / PC-1 (Apple M4, GPU istog čipa, OpenGL 4.1, put `fragment`)
- Commit: radno stablo na 182fb50 (osnova: Jacobi i SOR iz iste gradnje i istog pokretanja)
- Nivo i tehnika: GPU, druga metoda (mijenja rezultat, odluka D30)
- Hipoteza: Jacobi i SOR sporo uklanjaju dugačke greške, pa multigrid do iste tačnosti treba manje vremena, i razlika
  raste s mrežom.
- Postupak: `smoke_gpu_pressure`. Poslije 60 koraka se jednačina pritiska zadnjeg koraka rješava ponovo od p = 0, svakom
  metodom. Jedno zagrijavanje i 10 ponavljanja; vrijeme na CPU satu između dva `glFinish`.
- Parametri: V(0,2), omega 1,15, 4 iteracije na najgrubljem nivou. Gradnja: Release, AppleClang 21.0.0.21000101.
- Greška: rms ostatka (div − laplasijan p) po ćelijama zraka, prema rms ostatku za p = 0.

| Mreža | Metoda | Greška | Medijan (ms) | Raspon (ms) |
| :--- | :--- | ---: | ---: | ---: |
| 64³ | SOR 1,5, 6 it. | 25% | 2.509 | 2.296 do 3.056 |
| 64³ | SOR 1,5, 96 it. | 4,2% | 26.978 | 26.602 do 27.504 |
| 64³ | Jacobi, 40 it. | 7,5% | 6.072 | 5.935 do 6.331 |
| 64³ | Jacobi, 320 it. | 2,2% | 44.153 | 43.416 do 45.967 |
| 64³ | multigrid, 1 ciklus | 9,3% | 5.888 | 5.688 do 6.500 |
| 64³ | multigrid, 2 ciklusa | 0,7% | 10.707 | 10.524 do 11.140 |
| 64³ | multigrid, 4 ciklusa | 0,014% | 20.465 | 20.028 do 21.033 |
| 128³ | SOR 1,5, 6 it. | 68% | 9.522 | 8.833 do 11.002 |
| 128³ | SOR 1,5, 96 it. | 20% | 156.265 | 153.230 do 163.023 |
| 128³ | Jacobi, 40 it. | 21% | 19.877 | 18.482 do 24.533 |
| 128³ | Jacobi, 320 it. | 9,8% | 239.389 | 234.322 do 258.870 |
| 128³ | multigrid, 1 ciklus | 10% | 11.269 | 8.820 do 14.896 |
| 128³ | multigrid, 2 ciklusa | 1,3% | 17.372 | 16.792 do 18.276 |
| 128³ | multigrid, 4 ciklusa | 0,037% | 37.742 | 34.016 do 39.814 |
| 192³ | SOR 1,5, 6 it. | 100% | 27.394 | 25.180 do 30.593 |
| 192³ | SOR 1,5, 96 it. | 43% | 507.996 | 494.800 do 568.946 |
| 192³ | Jacobi, 40 it. | 31% | 83.762 | 59.518 do 123.791 |
| 192³ | Jacobi, 320 it. | 19% | 752.588 | 743.280 do 837.931 |
| 192³ | multigrid, 1 ciklus | 12% | 21.189 | 15.335 do 28.552 |
| 192³ | multigrid, 2 ciklusa | 1,8% | 46.919 | 43.554 do 56.260 |
| 192³ | multigrid, 4 ciklusa | 0,056% | 93.964 | 86.022 do 102.092 |
| kuća 192x40x152 | SOR 1,5, 6 it. | 29% | 6.673 | 6.220 do 6.995 |
| kuća 192x40x152 | SOR 1,5, 96 it. | 8,6% | 132.321 | 123.210 do 200.532 |
| kuća 192x40x152 | Jacobi, 40 it. | 9,3% | 30.378 | 18.552 do 55.626 |
| kuća 192x40x152 | Jacobi, 320 it. | 2,1% | 258.311 | 247.897 do 314.614 |
| kuća 192x40x152 | multigrid, 1 ciklus | 15% | 12.385 | 9.834 do 15.809 |
| kuća 192x40x152 | multigrid, 2 ciklusa | 1,7% | 17.825 | 17.253 do 18.602 |
| kuća 192x40x152 | multigrid, 4 ciklusa | 0,57% | 35.390 | 34.115 do 38.787 |

**S pri istoj tačnosti.** Osnova je najbrži izmjereni red (Jacobi 10 do 320, SOR 1,5 i 1,8 sa 3 do 96 iteracija) čija
greška nije veća od multigridove. Ako takvog nema, osnova je najtačniji red (svuda Jacobi 320), pa je S donja granica.

| Mreža | 1 ciklus | 2 ciklusa |
| :--- | ---: | ---: |
| 64³ | 1,03 (Δ +3%, prema Jacobi 40) | > 4,12 (Δ > +76%, prema Jacobi 320) |
| 128³ | 21,24 (Δ +95%, prema Jacobi 320) | > 13,78 (Δ > +93%, prema Jacobi 320) |
| 192³ | > 35,52 (Δ > +97%, prema Jacobi 320) | > 16,04 (Δ > +94%, prema Jacobi 320) |
| kuća 192x40x152 | 0,77 (Δ -29%, prema Jacobi 20) | > 14,49 (Δ > +93%, prema Jacobi 320) |

- **Hipoteza stoji za visoku tačnost i velike mreže.** S 2 ciklusa multigrid je na svakoj mreži tačniji od
  svakog izmjerenog reda za Jacobi i SOR, a najmanje 4 puta brži od najtačnijeg među njima.
- **Ne stoji za nisku tačnost na manjim mrežama.** S 1 ciklusom na 64³ i u kući dobitak nije
  dokazan: rasponi se preklapaju (presuda "šum"), a u kući je medijan i lošiji (S 0,77).
- SOR sa 6 iteracija (postavka scene) je na svim mrežama kraći od 2 ciklusa. Ko ne treba tačniji pritisak, multigridom ne
  dobija vrijeme.
- U kući poslije trećeg ciklusa greška pada sporije nego bez prepreka. Uzrok nije ispitan.
- **Nije izmjereno:** put `compute`, PC-2, poređenje s CPU-om (CPU nema multigrid), broj ciklusa potreban za vidljivo bolji dim.
- U `perf/results.csv` (`PC1-20261223-GPU001-*`) kolona `jacobi_iters` je broj iteracija, odnosno V-ciklusa, a `steps` broj
  ponavljanja.

Ponoviti: `GPU/build/smoke_gpu_pressure --mreza 128` i `--scena kuca`.

---

## 11. Multigrid s istom jednačinom na svim nivoima, PC-1 (2026-12-24, D30 / D31)

### GPU-002: zatvorene strane ćelija i na najfinijem nivou: ZADRŽATI (ispravka greške)

- Datum / računar: 2026-12-24 / PC-1 (Apple M4, OpenGL 4.1, put `fragment`). Commit: radno stablo na cf47444.
- Razlog: u zgradi (D31) je GPU-001 divergirao, jer najfiniji i grubi nivoi nisu isto računali prepreku od jedne ćelije.
- Postupak, parametri i greška kao u GPU-001, plus `--scena zgrada`. Jedno zagrijavanje, 10 ponavljanja.
- Kod prepreka svaka metoda mjeri ostatak **svoje** jednačine (`Multigrid.h`), pa su greške multigrida i Jacobi/SOR u kući i
  zgradi samo približno uporedive. Bez prepreka je jednačina ista.

| Mreža | Metoda | Greška | Medijan (ms) | Raspon (ms) |
| :--- | :--- | ---: | ---: | ---: |
| 64³ | SOR 1,5, 6 it. | 25% | 2.881 | 2.752 do 3.334 |
| 64³ | Jacobi, 40 it. | 7,5% | 6.498 | 6.365 do 6.878 |
| 64³ | Jacobi, 320 it. | 2,2% | 50.539 | 47.619 do 59.516 |
| 64³ | multigrid, 1 ciklus | 9,3% | 6.021 | 5.625 do 7.649 |
| 64³ | multigrid, 2 ciklusa | 0,69% | 10.895 | 10.496 do 10.969 |
| 64³ | multigrid, 4 ciklusa | 0,014% | 20.588 | 19.692 do 20.939 |
| 128³ | SOR 1,5, 6 it. | 68% | 8.340 | 7.692 do 9.265 |
| 128³ | Jacobi, 40 it. | 21% | 25.948 | 19.617 do 33.647 |
| 128³ | Jacobi, 320 it. | 9,8% | 239.325 | 226.733 do 430.726 |
| 128³ | multigrid, 1 ciklus | 10% | 12.329 | 10.587 do 13.459 |
| 128³ | multigrid, 2 ciklusa | 1,3% | 22.647 | 20.335 do 27.635 |
| 128³ | multigrid, 4 ciklusa | 0,037% | 44.712 | 41.675 do 56.245 |
| 192³ | SOR 1,5, 6 it. | 100% | 33.152 | 29.432 do 36.132 |
| 192³ | Jacobi, 40 it. | 31% | 83.548 | 62.567 do 96.305 |
| 192³ | Jacobi, 320 it. | 19% | 759.005 | 744.291 do 823.996 |
| 192³ | multigrid, 1 ciklus | 12% | 28.433 | 20.877 do 37.588 |
| 192³ | multigrid, 2 ciklusa | 1,9% | 63.464 | 55.333 do 76.067 |
| 192³ | multigrid, 4 ciklusa | 0,056% | 135.653 | 113.097 do 200.261 |
| kuća 192x40x152 | SOR 1,5, 6 it. | 29% | 6.545 | 6.133 do 6.904 |
| kuća 192x40x152 | Jacobi, 40 it. | 9,3% | 28.409 | 19.883 do 50.233 |
| kuća 192x40x152 | Jacobi, 320 it. | 2,1% | 252.525 | 245.581 do 312.442 |
| kuća 192x40x152 | multigrid, 1 ciklus | 14% | 12.111 | 10.062 do 16.995 |
| kuća 192x40x152 | multigrid, 2 ciklusa | 1,5% | 18.043 | 17.339 do 18.371 |
| kuća 192x40x152 | multigrid, 4 ciklusa | 0,53% | 38.880 | 37.549 do 40.945 |
| zgrada 240x64x192 | SOR 1,5, 6 it. | 16% | 14.801 | 13.468 do 19.283 |
| zgrada 240x64x192 | Jacobi, 40 it. | 12% | 125.138 | 113.314 do 194.636 |
| zgrada 240x64x192 | Jacobi, 320 it. | 12% | 1048.942 | 1034.238 do 1135.294 |
| zgrada 240x64x192 | multigrid, 1 ciklus | 18% | 17.983 | 16.308 do 19.350 |
| zgrada 240x64x192 | multigrid, 2 ciklusa | 1,9% | 30.406 | 28.495 do 32.987 |
| zgrada 240x64x192 | multigrid, 4 ciklusa | 1,1% | 68.647 | 54.706 do 101.202 |

**S pri istoj tačnosti** (izbor osnove kao u GPU-001; ">" = osnova je manje tačna, S je donja granica):

| Mreža | 1 ciklus | 2 ciklusa |
| :--- | ---: | ---: |
| 64³ | 1,08 (prema jacobi 40, šum) | > 4,64 (prema jacobi 320) |
| 128³ | 19,41 (prema jacobi 320) | > 10,57 (prema jacobi 320) |
| 192³ | > 26,69 (prema jacobi 320) | > 11,96 (prema jacobi 320) |
| kuća 192x40x152 | 0,83 (prema jacobi 20, šum) | > 14,00 (prema jacobi 320) |
| zgrada 240x64x192 | 0,82 (prema sor_1.5 6, šum) | > 1,83 (prema jacobi 20) |

- Bez prepreka je greška kao u GPU-001. Vrijeme na 128³ i 192³ je veće nego u GPU-001 (druga sesija, pa samo okvirno);
  mogući razlog je tekstura otvorenih strana (`RGBA32F`) koja se sada čita i na najfinijem nivou. Nije ispitano.
- U zgradi osnova Jacobi i SOR ne ide ispod 12% ni s više iteracija, pa S tamo nema puno značenje.
- Širenje dima u zgradi i gubitak dima sa SOR-om: `GPU/README.md`, odjeljak 7.
- **Nije izmjereno:** put `compute`, PC-2, CPU sa svim nitima.

### GPU-003: red-black SOR preskače ćelije unutar prepreka (D32): ZADRŽATI (ispravka greške)

- **Hipoteza:** po CPU pravilu SOR računa i ćelije unutar zida, a crne ćelije uz zid čitaju taj pogrešan pritisak. Bez njih greška
  treba padati s brojem iteracija, a vrijeme iteracije ostati približno isto.
- **Mjerenje:** 2026-12-24, PC-1 (Apple M4, OpenGL 4.1, put `fragment`), Release, `smoke_gpu_pressure --scena zgrada --ponavljanja 10
  --sor cpu|gpu`, 240x64x192, poslije 60 koraka, jedno zagrijavanje, ista sesija. Greška je RMS ostatak prema p = 0; svaka
  varijanta ima svoje stanje poslije 60 koraka.

| Iteracija | Greška, CPU pravilo | Greška, preskače | CPU pravilo, ms (min do max) | Preskače, ms (min do max) | S | Δ |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 3 | 37,8% | 44,8% | 6,16 (5,29 do 7,14) | 6,54 (5,64 do 7,34) | 0,94 | -6,2% |
| 6 | 16,5% | 20,5% | 11,22 (11,13 do 11,88) | 12,01 (11,91 do 12,47) | 0,93 | -7,0% |
| 12 | 12,1% | 9,5% | 20,09 (19,93 do 20,76) | 21,59 (21,37 do 22,15) | 0,93 | -7,5% |
| 24 | 11,9% | 4,8% | 37,88 (37,39 do 39,04) | 40,81 (40,61 do 42,63) | 0,93 | -7,7% |
| 48 | 12,1% | 2,8% | 74,17 (72,73 do 75,38) | 79,76 (78,62 do 81,41) | 0,93 | -7,5% |
| 96 | 12,3% | 1,9% | 144,42 (143,69 do 147,19) | 157,04 (156,46 do 158,37) | 0,92 | -8,7% |

- Iteracija je oko 7% sporija, a greška više ne staje na 12%, nego pada do 1,9%. Sa 6 iteracija ostatak nije manji (20,5% prema
  16,5%): dobit je u dimu koji se više ne gubi (27 130 -> 96 522 poslije 300 koraka, `GPU/README.md`, odjeljak 7).
- **Okvirno, nije po protokolu** (po jedno pokretanje, srednje vrijeme slike, 500 slika, pogled niz hodnik s bojama): 196,5 ms -> 122,4 ms kad
  se zrak prema svjetlu prekine čim ostane manje od 0,1% svjetla, i 79,4 ms kad se uz to boja crta iz 16-bitne teksture. Zadnji
  broj je iz scene poslije D33, pa nije čisto poređenje.
- **Nije izmjereno:** put `compute`, PC-2, cijena boja po protokolu.

### GPU-004: dim u pola rezolucije i svjetlo jednom po ćeliji (D34): ZADRŽATI

Samo **crtanje**. Korak simulacije se ne mijenja, pa ovo nije ubrzanje simulacije i ne ulazi u S prema CPU-u.

- **Hipoteza 1:** cijena crtanja raste s brojem piksela, pa četvrtina piksela treba smanjiti crtanje dima do 4 puta.
- **Hipoteza 2:** susjedni zraci računaju skoro isto svjetlo; jednom po ćeliji je dovoljno.
- **Mjerenje:** 2026-12-24, PC-1 (Apple M4, OpenGL 4.1, put `fragment`), Release, prozor 2560x1440, `SMOKE_GPU_MEASURE=10`: poslije 400 slika
  svi načini se smjenjuju u 10 krugova (jedan krug zagrijavanja), na kraju slike `glFinish`. "Stoji" = simulacija zamrznuta, svi crtaju isti
  dim; "radi" = uz korak simulacije, kao u upotrebi. Vrijeme je cijela slika (scena, dim, panel), medijan u ms.

| Pogled | Staro | Pola rez. | Svjetlo | Oboje | S (oboje) |
| :--- | ---: | ---: | ---: | ---: | ---: |
| Hodnik, dim u boji, stoji | 85,0 | 28,1 | 46,1 | 17,2 | 4,94 |
| Kuhinja (`Pozar`), stoji | 62,5 | 21,6 | 29,5 | 12,7 | 4,92 |
| Stepenište, stoji | 22,0 | 10,5 | 22,7 | 11,1 | 1,99 |
| Izvana, stoji | 14,4 | 9,9 | 12,7 | 9,0 | 1,60 |
| Kuća, stoji | 31,8 | 13,8 | 24,4 | 11,6 | 2,73 |
| Hodnik, dim u boji, radi | 113,1 | 54,0 | 73,6 | 43,8 | 2,58 |
| Kuhinja (`Pozar`), radi | 78,8 | 42,6 | 49,3 | 33,9 | 2,32 |
| Stepenište, radi | 46,5 | 33,2 | 44,3 | 32,5 | 1,43 |
| Izvana, radi | 35,6 | 30,9 | 34,1 | 30,3 | 1,18 |
| Kuća, radi | 48,8 | 26,3 | 36,2 | 22,2 | 2,20 |

- **Slika:** razlika prema starom crtanju je u svim pogledima najviše 40 od 255, a manje od 0,01% piksela se razlikuje za više od 16.
- **Nije pomoglo:** svjetlo na mreži 2x2x2 ćelije je jednako brzo kao po ćeliji (razlika unutar šuma), pa ostaje tačnije. Na stepeništu, gdje je dima
  malo, svjetlo po ćeliji ne ubrzava ništa. U sceni s kutijom (64³) slika traje oko 10 ms i razlika se ne vidi.
- Poslije ovoga je najveći dio slike sam korak simulacije.
- **Nije izmjereno:** put `compute`, PC-2, veća mreža zgrade (360x96x288).

### GPU-005: GPU prema CPU-u sa svim nitima, šest mreža (samo mjerenje)

- **Hipoteza:** prolazi na GPU-u imaju stalnu cijenu pokretanja, pa S prema CPU-u sa svim nitima treba rasti s brojem ćelija.
- **Mjerenje:** 2026-12-24, PC-1 (Apple M4, 4 + 6 jezgara; OpenGL 4.1, put `fragment`), Release, `smoke_gpu_compare`, kod `9d2361f`. Dvije gradnje:
  bez OpenMP-a (1 nit) i s `libomp` 23.1.8 (10 niti). 10 krugova poslije jednog zagrijavanja; u krugu redom sve mreže s 1 niti, pa sve s 10.
  40 koraka (192³: 20, zgrada: 30), prva petina se ne računa. CPU i GPU korak se smjenjuju, GPU vrijeme je s `glFinish`. U tabeli je medijan 10 medijana.
  GPU kolona je iz pokretanja s 10 niti; S prema 1 niti koristi GPU vrijeme iz pokretanja s 1 niti. SOR po CPU pravilu (`--sor cpu`).

| Mreža | Scenarij | CPU 1 nit, ms | CPU 10 niti, ms (min do max) | GPU, ms (min do max) | S prema 1 niti | S prema 10 niti | Δ prema 10 niti |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | Jacobi, 40 it. | 0,77 | 4,29 (4,20 do 4,54) | 6,20 (6,14 do 6,35) | 0,13 | **0,69** | -44,4% |
| 32³ | SOR, 6 it. | 1,34 | 0,86 (0,85 do 0,91) | 2,59 (2,58 do 2,68) | 0,48 | **0,33** | -199,4% |
| 32³ | SOR, prepreke i ventilator | 1,41 | 1,15 (1,13 do 1,17) | 3,85 (3,79 do 3,94) | 0,35 | **0,30** | -234,8% |
| 32³ | SOR, pomična prepreka | 1,42 | 1,16 (1,14 do 1,18) | 3,84 (3,78 do 3,97) | 0,36 | **0,30** | -231,0% |
| 64³ | Jacobi, 40 it. | 5,95 | 7,82 (7,64 do 7,92) | 7,01 (6,98 do 7,25) | 0,85 | **1,12** | 10,4% |
| 64³ | SOR, 6 it. | 10,64 | 3,06 (3,05 do 3,11) | 3,35 (3,32 do 3,41) | 2,58 | **0,91** | -9,5% |
| 64³ | SOR, prepreke i ventilator | 11,03 | 3,41 (3,38 do 3,43) | 4,64 (4,58 do 4,81) | 2,06 | **0,73** | -36,3% |
| 64³ | SOR, pomična prepreka | 11,06 | 3,45 (3,40 do 3,47) | 4,62 (4,57 do 4,74) | 2,23 | **0,75** | -34,1% |
| 96³ | Jacobi, 40 it. | 46,14 | 17,19 (16,54 do 17,45) | 10,16 (9,35 do 10,94) | 2,59 | **1,69** | 40,9% |
| 96³ | SOR, 6 it. | 46,20 | 8,59 (8,37 do 8,71) | 5,27 (5,13 do 5,33) | 5,62 | **1,63** | 38,6% |
| 96³ | SOR, prepreke i ventilator | 50,70 | 10,61 (10,16 do 11,56) | 6,80 (6,76 do 7,33) | 4,23 | **1,56** | 35,9% |
| 96³ | SOR, pomična prepreka | 50,17 | 10,79 (10,22 do 10,95) | 6,82 (6,77 do 7,03) | 4,78 | **1,58** | 36,8% |
| 128³ | Jacobi, 40 it. | 81,89 | 30,34 (28,77 do 31,13) | 19,17 (18,77 do 19,55) | 4,13 | **1,58** | 36,8% |
| 128³ | SOR, 6 it. | 96,03 | 18,55 (17,90 do 19,05) | 11,41 (10,72 do 12,11) | 5,07 | **1,62** | 38,4% |
| 128³ | SOR, prepreke i ventilator | 105,75 | 22,76 (21,92 do 23,38) | 15,08 (14,49 do 16,25) | 4,90 | **1,51** | 33,7% |
| 128³ | SOR, pomična prepreka | 101,09 | 22,54 (21,99 do 23,26) | 15,95 (14,92 do 17,41) | 4,63 | **1,41** | 29,2% |
| 192³ | Jacobi, 40 it. | 153,34 | 69,14 (67,09 do 74,04) | 57,81 (57,50 do 61,69) | 2,42 | **1,20** | 16,4% |
| 192³ | SOR, 6 it. | 297,48 | 60,03 (57,96 do 62,07) | 32,58 (32,41 do 35,04) | 8,26 | **1,84** | 45,7% |
| 192³ | SOR, prepreke i ventilator | 315,55 | 72,06 (71,38 do 77,13) | 44,80 (44,63 do 47,05) | 6,22 | **1,61** | 37,8% |
| 192³ | SOR, pomična prepreka | 316,28 | 73,31 (72,26 do 76,08) | 44,88 (44,56 do 45,79) | 6,48 | **1,63** | 38,8% |
| zgrada 240x64x192 | SOR, požar i vrata | 141,58 | 35,67 (35,10 do 39,82) | 20,63 (20,42 do 21,95) | 5,22 | **1,73** | 42,2% |

- **Hipoteza je djelimično potvrđena.** Do 64³ GPU nije brži (osim Jacobija prema 10 niti), a od 96³ jeste, u svim scenarijima. Poslije toga S ne raste stalno: ostaje oko 1,2
  do 1,8. Uzrok nije ispitan; moguće je da i CPU i GPU čekaju istu, zajedničku memoriju M4.
- **Jacobi do 64³:** 10 niti je sporije od jedne (64³: 7,82 prema 5,95 ms), pa je prema bržoj CPU varijanti S = 0,85, a ne 1,12.
- **Zgrada:** S = 1,73 prema 10 niti i 5,22 prema jednoj. Ranijih 9,36 (jedno pokretanje, CPU 275,4 ms) se **nije ponovilo**: sada je CPU s
  jednom niti 141,58 ms, a sa istih 60 koraka 143,54 ms. Razlog starog broja nije poznat; ne koristiti ga.
- **Tačnost:** L1 razlika je u svim kockama ispod 1,4e-5. U zgradi je 1,4e-6 poslije 10 koraka, a 0,099 poslije 30. Isto daje i verzija prije D35 (`e5acad4`), i s otvorenim
  vratima. Bez pojačanja vrtloga (`vorticityEps = 0`) ostaje 1,4e-6 i poslije 30 koraka: vrtlozi pojačavaju razliku u zaokruživanju.
- **Nije izmjereno:** put `compute`, PC-2, vrijeme po fazama, CPU samo s 4 brza jezgra. CPU na ARM-u nema AVX2 jezgra, pa odnos na PC-2 može biti drugačiji.

### GPU-006: GPU korak po fazama (samo mjerenje)

- **Pitanje:** koja faza GPU koraka traje najduže, da se zna šta se isplati ubrzati.
- **Mjerenje:** 2026-12-24, PC-1 (Apple M4, OpenGL 4.1, put `fragment`), Release, na punjaču, Low Power Mode isključen, kod `488a159`, `GPU/build-omp` (`libomp`, 10 niti).
  10 krugova poslije jednog zagrijavanja, 60 koraka, prva petina se ne računa; u tabeli je medijan 10 medijana. SOR po CPU pravilu.
- **Način (`--faze cekanje`):** u svakom drugom koraku program poslije svake faze pozove `glFinish` i pročita sat. Koraci između su obični, pa se zbir faza poredi s njima.

| Faza (ms, udio u zbiru) | zgrada | 128³ Jacobi, 40 it. | 128³ SOR, 6 it. | 128³ SOR, prepreke | 128³ SOR, pomična prepreka |
| :--- | ---: | ---: | ---: | ---: | ---: |
| izvori | 1,62 (6 %) | 1,42 (6 %) | 1,45 (9 %) | 1,43 (8 %) | 1,45 (8 %) |
| sile | 4,86 (19 %) | 2,61 (12 %) | 2,94 (18 %) | 3,35 (18 %) | 3,50 (18 %) |
| advekcija brzine | 2,83 (11 %) | 1,20 (5 %) | 1,59 (10 %) | 1,92 (10 %) | 2,20 (12 %) |
| divergencija + gradijent | 4,09 (16 %) | 2,23 (10 %) | 2,67 (16 %) | 3,28 (17 %) | 3,08 (16 %) |
| pritisak | **9,86 (39 %)** | **13,44 (60 %)** | **5,79 (36 %)** | **6,90 (36 %)** | **6,92 (36 %)** |
| advekcija dima i toplote | 2,34 (9 %) | 1,25 (6 %) | 1,68 (10 %) | 1,64 (9 %) | 1,86 (10 %) |
| zbir faza (min do max) | 25,47 (24,68 do 26,10) | 22,53 (21,99 do 22,73) | 16,25 (15,37 do 16,93) | 18,90 (18,20 do 19,38) | 19,09 (18,57 do 20,44) |
| pritisak (min do max) | 9,86 (9,51 do 10,41) | 13,44 (13,20 do 13,59) | 5,79 (5,26 do 6,31) | 6,90 (6,53 do 7,59) | 6,92 (6,52 do 8,24) |
| običan GPU korak (min do max) | 21,02 (20,52 do 21,86) | 18,93 (18,72 do 19,31) | 10,72 (10,70 do 10,73) | 14,47 (14,44 do 14,92) | 14,59 (14,47 do 16,86) |
| zbir / običan korak | 122 % | 119 % | 152 % | 131 % | 129 % |
| CPU 10 niti (min do max) | 33,84 (33,61 do 39,36) | 28,32 (28,07 do 28,68) | 17,71 (17,66 do 17,90) | 21,67 (21,40 do 21,95) | 21,80 (21,55 do 24,11) |
| S (CPU / običan GPU korak) | 1,61 | 1,50 | 1,65 | 1,50 | 1,49 |

- **Najsporiji je pritisak** u svih pet slučajeva. U zgradi su to 18 prolaza: 6 iteracija, u svakoj crvene ćelije, crne ćelije i produženje u zidove.
- **Zbir nije jednak koraku.** Veći je za 19 do 52 %, jer čekanje poslije svake faze košta i faze se ne mogu preklapati. Udjeli su zato približni: pritisak u zgradi je
  39 % zbira, a 47 % običnog koraka. Kratke faze (izvori) su najviše precijenjene.
- **Šta nije uspjelo:** `GL_TIME_ELAPSED` upiti (`--faze upiti`). U zgradi daju zbir 45,05 ms, a korak traje 20,52 ms (219 %). Vjerovatno se prolazi na M4
  preklapaju pa se isto vrijeme broji više puta; uzrok nije ispitan. Zato ni vremena faza u prozoru vizualizacije na Macu nisu tačna.
- **Cijena upita:** nije mjerljiva. Zgrada bez mjerenja 20,54 ms (20,43 do 20,73), s upitima 20,52 ms, pa GPU-005 (s upitima) ostaje uporediv.
- **S u zgradi** je ovdje 1,65 bez mjerenja faza (GPU-005: 1,73, ali s 30 koraka umjesto 60).
- **Procjena, nije izmjereno:** ako bi pritisak trajao upola kraće, korak zgrade bi bio oko 16 do 17 ms, a S oko 2,0 do 2,2. Da pritisak ne traje ništa, S bi bio oko 2,7 do 3,0.
- **Nije izmjereno:** put `compute`, PC-2, divergencija odvojeno od gradijenta.

### GPU-007: red-black SOR u pakovanim teksturama (D36)

- **Hipoteza:** pritisak je najsporija faza (GPU-006), a svaki prolaz radi na cijeloj teksturi iako mijenja pola ćelija. Ako svaka boja ima svoju teksturu, s 4 ćelije u
  jednom tekselu, i ako produženje u zidove uđe u iste prolaze, GPU čita i piše manje, pa pritisak treba biti kraći uz isti rezultat.
- **Mjerenje:** 2026-12-24, PC-1 (Apple M4, OpenGL 4.1, put `fragment`), Release, na punjaču, Low Power Mode isključen, kod `615b17b`. CPU: `GPU/build-omp` (10 niti) i `GPU/build` (1 nit).
  10 krugova poslije zagrijavanja, u krugu redom GPU prije i sada (redoslijed se mijenja), pa CPU. GPU i CPU se mjere **odvojeno** (`--samo gpu`, `--samo cpu`).
  Koraci GPU / CPU: 100 / 40 (192³: 50 / 20, zgrada: 200 / 60, jedna nit: 30, na 128³ 20), prva petina se ne računa. „Prije“ je `--pakovano ne`. SOR po CPU pravilu.

| Mreža | Scenarij | CPU 10 niti, ms (min do max) | GPU prije, ms (min do max) | GPU sada, ms (min do max) | GPU prije / sada | S prije | S sada | Δ prema 10 niti |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 64³ | Jacobi, 40 it. | 7,49 (7,46 do 7,61) | 7,17 (7,13 do 7,26) | 7,19 (7,09 do 7,26) | 1,00 | 1,04 | **1,04** | 4,0% |
| 64³ | SOR, 6 it. | 3,11 (3,08 do 3,40) | 3,24 (3,21 do 3,26) | 3,78 (3,76 do 3,81) | 0,86 | 0,96 | **0,82** | -21,5% |
| 64³ | SOR, prepreke i ventilator | 3,44 (3,39 do 3,53) | 4,68 (4,62 do 4,72) | 4,52 (4,50 do 4,55) | 1,04 | 0,74 | **0,76** | -31,4% |
| 64³ | SOR, pomična prepreka | 3,44 (3,39 do 3,48) | 4,64 (4,61 do 4,70) | 4,76 (4,73 do 4,83) | 0,97 | 0,74 | **0,72** | -38,7% |
| 96³ | Jacobi, 40 it. | 16,62 (16,25 do 16,83) | 8,75 (8,68 do 8,89) | 8,82 (8,69 do 8,96) | 0,99 | 1,90 | **1,88** | 46,9% |
| 96³ | SOR, 6 it. | 8,79 (8,23 do 11,00) | 4,74 (4,72 do 4,97) | 4,83 (4,78 do 5,00) | 0,98 | 1,86 | **1,82** | 45,1% |
| 96³ | SOR, prepreke i ventilator | 10,09 (9,67 do 10,64) | 6,31 (6,29 do 6,73) | 5,79 (5,71 do 5,82) | 1,09 | 1,60 | **1,74** | 42,6% |
| 96³ | SOR, pomična prepreka | 10,21 (9,90 do 10,57) | 6,33 (6,31 do 6,37) | 6,03 (5,95 do 6,06) | 1,05 | 1,61 | **1,69** | 41,0% |
| 128³ | Jacobi, 40 it. | 31,14 (28,92 do 32,00) | 20,04 (18,10 do 23,25) | 18,42 (18,08 do 19,39) | 1,09 | 1,55 | **1,69** | 40,8% |
| 128³ | SOR, 6 it. | 18,80 (17,84 do 19,31) | 11,13 (10,23 do 11,62) | 8,75 (8,66 do 8,82) | 1,27 | 1,69 | **2,15** | 53,4% |
| 128³ | SOR, prepreke i ventilator | 23,11 (21,80 do 23,86) | 14,84 (13,82 do 15,09) | 11,64 (11,40 do 11,67) | 1,27 | 1,56 | **1,99** | 49,6% |
| 128³ | SOR, pomična prepreka | 22,34 (21,90 do 22,66) | 14,03 (13,92 do 14,28) | 11,68 (11,59 do 11,77) | 1,20 | 1,59 | **1,91** | 47,7% |
| 192³ | Jacobi, 40 it. | 76,33 (68,65 do 80,65) | 64,95 (56,83 do 70,13) | 65,93 (56,77 do 70,87) | 0,99 | 1,18 | **1,16** | 13,6% |
| 192³ | SOR, 6 it. | 63,87 (58,06 do 67,24) | 34,25 (31,93 do 35,66) | 27,55 (27,22 do 28,55) | 1,24 | 1,87 | **2,32** | 56,9% |
| 192³ | SOR, prepreke i ventilator | 75,22 (70,75 do 78,64) | 46,77 (44,05 do 48,13) | 36,95 (36,39 do 38,00) | 1,27 | 1,61 | **2,04** | 50,9% |
| 192³ | SOR, pomična prepreka | 74,57 (73,26 do 76,14) | 44,63 (44,00 do 45,22) | 36,92 (36,73 do 37,83) | 1,21 | 1,67 | **2,02** | 50,5% |
| zgrada | SOR, požar i vrata | 36,25 (33,98 do 37,50) | 20,77 (19,85 do 21,48) | 16,12 (15,91 do 16,42) | 1,29 | 1,75 | **2,25** | 55,5% |

- **Zgrada:** pritisak 9,86 (9,14 do 10,32) → 5,33 (5,24 do 5,40) ms (`--faze cekanje`), 1,85 puta kraće; cijeli korak 1,29 puta kraći. **S = 2,25** prema 10 niti i **8,81** prema jednoj niti (142,09 (141,40 do 144,84) ms).
- **S zavisi i od CPU-a:** u ovoj sesiji je CPU u zgradi bio 36,25 ms (raspon do 37,50), a u sesiji sat ranije, istog CPU koda, 33,84 ms. S tim bi S bio 2,10, pa ga treba čitati kao 2,1 do 2,25.
- **Hipoteza je potvrđena od 128³.** Na 96³ je dobitak do 9 %, a na 64³ je SOR bez prepreka sporiji (0,86): cijena pakovanja i raspakivanja je tu veća od uštede. Jacobi se nije mijenjao, a na 128³ mu se
  medijani razlikuju 9 %, pa je to mjera šuma.
- **Tačnost:** pakovano prema starom najviše 4,1e-6 gustine (najveća 3,33) na dvije mreže, oba pravila zida, sa i bez pomične prepreke (`smoke_gpu_check`). Prema CPU-u: L1 najviše 3,0e-5 na 64³ poslije 100
  koraka, u zgradi 1,5e-6 poslije 10. Provjereno istim programom prije i poslije mjerenja.
- **Međukorak, samo odvojene boje (jedna ćelija po tekselu):** 10 krugova uz smjenjivanje CPU-a i GPU-a: pritisak u zgradi 10,06 → 7,69 ms, korak 21,44 → 20,46 ms. Zamijenjen pakovanjem, kod nije sačuvan.
- **Zašto `--samo`:** kad se CPU i GPU smjenjuju u istom programu, brži pritisak usporava ostale faze (sile 4,8 → 6,3 ms) i CPU (34 → 40 ms), pa korak ostaje oko 20,5 ms. Uzrok nije ispitan; moguće je da
  sistem spusti takt. Stara verzija daje isto na oba načina (oko 21 ms), pa brojevi iz GPU-005 ostaju uporedivi.
- **Šta nije prihvaćeno, 16-bitna polja** (`RGBA16F` umjesto `RGBA32F` za brzinu i pakovani pritisak): korak zgrade 10,71 ms (10,66 do 10,76), ali L1 prema CPU-u poslije 10 koraka je 1,0e-2 umjesto 1,5e-6.
  Upola manje podataka tako mnogo ubrza korak, pa je vjerovatno da GPU na M4 najviše čeka memoriju, koju dijeli s CPU-om.
- **Greška u postupku:** taj 16-bitni program je prvo greškom izmjeren kao rezultat (S = 3,16), jer `make` nije ponovo preveo fajlove vraćene u istoj sekundi. Otkriveno provjerom tačnosti; mjerenje je ponovljeno.
- **Nije izmjereno:** put `compute` i PC-2.

### GPU-008: zavisi li dim u zgradi od `dt` (samo mjerenje)

- **Pitanje (Ermin, PR #22):** od D37 `dt` prati FPS, pa brži računar uradi više kraćih koraka za istu sekundu. Mijenja li to izgled?
- **Mjerenje:** 2026-12-24, PC-1, put `fragment`, kod `a3bf961`, `smoke_gpu_viz`, zgrada 240x64x192 sa zadanim postavkama, 20 s simuliranog vremena.
  `SMOKE_BUILDING_DT=<s> SMOKE_BUILDING_LOG=1`. Po jedno pokretanje; isti `dt` daje isti ispis (provjereno za 1/15 s). Zbir gustine:

| `dt` | Koraka | Kuhinja (vatra) | Hodnik | Ostatak prizemlja | Ukupno | Prema 1/15 s |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1/15 s | 300 | 48 278 | 10 136 | 29 316 | 87 789 | – |
| 1/30 s | 600 | 50 977 | 7 327 | 13 993 | 72 306 | -18 % |
| 1/60 s | 1200 | 44 200 | 7 359 | 15 461 | 67 030 | -24 % |
| 1/75 s | 1500 | 42 082 | 7 344 | 16 748 | 66 175 | -25 % |
| 1/120 s | 2400 | 39 089 | 7 572 | 18 439 | 65 104 | -26 % |

- **Zaključak:** da, izgled zavisi od `dt`. Najveći skok je između 1/15 i 1/30 s; od 1/30 do 1/120 s ukupna količina padne još 10 %. Uzrok nije ispitan (razmazivanje advekcije samo po sebi
  ne objašnjava manju ukupnu količinu). S se ne mijenja, jer mjerni programi imaju stalan `dt`.
- **Greška u postupku:** prva serija je odbačena, jer je prozor primao miša i tastere tokom mjerenja. Sada ih uz `SMOKE_BUILDING_DT` ne prima.

### GPU-009: nagib ventilatora dalje od vatre (samo prozor, ne brzina)

- **Pitanje (Adi):** zašto ventilator slabije pomjera dim kad se odmakne od izvora i dok se vuče.
- **Mjerenje:** 2026-12-24, PC-1, zgrada poslije 40 s punjenja, zatim 3 s s ventilatorom, `dt` = 1/30 s, multigrid s jednim ciklusom. Po jedno pokretanje, privremeni program (nije sačuvan).
  „Pomjeren dim“ je pola zbira razlika gustine prema istom stanju bez ventilatora; u njemu je i haotično razilaženje, pa se čita samo unutar iste lokacije.

| Mjesto | Nagib | Zrak u mlazu, stoji / vuče se 2 m/s | Pomjeren dim, stoji | Pomjeren dim, vuče se 2 m/s |
| :--- | ---: | ---: | ---: | ---: |
| kuhinja, uz vatru | 15° | 3,73 / 3,10 m/s | 33 630 | 40 824 |
| kuhinja, uz vatru | 35° | 3,61 / 3,05 m/s | 45 142 | 57 811 |
| istočna soba | 15° | 3,81 / 3,17 m/s | 11 298 | 14 351 |
| istočna soba | 35° | 3,69 / 3,10 m/s | 14 929 | 18 229 |
| hodnik (skoro bez dima) | 15° | 3,81 / 3,18 m/s | 10 792 | 11 271 |
| hodnik (skoro bez dima) | 35° | 3,68 / 3,04 m/s | 10 623 | 11 345 |

- **Zaključak:** mlaz je svuda skoro jednako jak, ali je dim pod plafonom: u istočnoj sobi je gustina 1,53 na 2,5 do 3 m, a 0,05 na 1 do 1,5 m. Zadani nagib novog ventilatora je zato 35°.
- **Prvi ventilator ostaje na 10°:** s 35° je u hodniku poslije 400 koraka 6 395 dima umjesto 13 395.
- **Kućište kao prepreka** (dodano poslije `c9e049c`): predmet se 2 s vuče brzinom 2 m/s kroz dim uz vatru, `dt` = 1/30 s, po jedno pokretanje. Pomjeren dim u kuhinji:

| Predmet | Ćelija | Pomjeren dim |
| :--- | ---: | ---: |
| ventilator, ugašen, samo kućište | 94 | 4 339 |
| ventilator, mlaz bez kućišta (prije) | 0 | 30 757 |
| ventilator, mlaz i kućište (sada) | 94 | 30 793 |
| stolica | 160 | 5 924 |
| ormar | 2 184 | 14 239 |

  Prije je ugašen ventilator prolazio kroz dim bez ikakvog traga. S kućištem je u hodniku poslije 400 koraka (prvi ventilator, miruje) 11 987 dima umjesto 13 395.
- **Radijus i rub mlaza (D38):** isto stanje, nagib 35°, 3 s, po jedno pokretanje. „Staro“ je CPU pravilo, a „novo“ gleda zaklon od sredine ventilatora. Pomjeren dim:

| Mjesto | Radijus | Staro | Novo | Novo, `rimBoost` 1 | Novo, `rimBoost` 3 | Novo, `rimBoost` 8 |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| kuhinja, prema vatri | 0,5 m | 46 191 | 45 797 | 51 777 | 58 399 | 60 933 |
| kuhinja, prema vatri | 1,0 m | 93 193 | 95 989 | 104 104 | 115 472 | 116 603 |
| kuhinja, prema vatri | 1,5 m | 91 250 | 102 747 | 106 954 | 111 929 | 115 798 |
| kuhinja, od vatre | 0,5 m | 30 689 | 30 104 | 32 931 | 34 826 | 35 686 |
| kuhinja, od vatre | 1,0 m | 65 107 | 63 651 | 67 808 | 72 657 | 74 566 |
| kuhinja, od vatre | 1,5 m | 85 812 | 81 461 | 90 595 | 99 736 | 104 949 |
| istočna soba, od izvora | 0,5 m | 11 389 | 11 164 | 12 023 | 12 876 | nije izmjereno |

  Sama popravka zaklona vidi se samo u uglu s radijusom 1,5 m (+13 %); drugdje je razlika do 5 % u oba smjera. Dnevna soba nije izmjerena, serija je prekinuta.
- **Kruženje dima (2026-12-25):** kuhinja od početka, vatra i zadani ventilator iza nje (6 m/s, nagib 10°), `dt` 1/30 s, poslije 20 s, po jedno pokretanje. Vrtnja je zbir momenta brzine oko sredine sobe podijeljen najvećim
  mogućim (0 = nema kruženja, 1 = sve u istom smjeru).

| Ventilator | Vrtnja 1 do 2 m | Brzina zraka 1 do 2 m, m/s |
| :--- | ---: | ---: |
| isključen | 0,02 | 0,15 |
| radijus 0,5 m (zadano), `rimBoost` 0 | 0,32 | 0,95 |
| radijus 0,5 m (zadano), `rimBoost` 3 | 0,39 | 1,39 |
| radijus 1,0 m, `rimBoost` 0 | 0,81 | 2,96 |
| radijus 1,0 m, `rimBoost` 3 | 0,77 | 3,62 |

  Kruženje pravi ventilator, a jači rub mu ubrza zrak. Zato `rimBoost` nije stalno 3, nego klizač `Jaci rub` u prozoru zgrade, zadano 0. Popravka zaklona ovdje ne mijenja ništa.
- **Predmet kroz dim (2026-12-25):** isto stanje, predmet se 2 s vuče 2 m/s dok ventilator radi. Promijenjen dim ispod 1 m i iznad 2 m: stol 40 % i 7 %, ormar 53 % i 20 %. Stari i novi `setObstacles` (D38) daju iste brojeve.

### GPU-010: tekstura u `fillUncovered` se čuva: ZADRŽATI

- **Hipoteza (Ermin, PR #22):** `setObstacles` pri pomjeranju pravi novu 3D teksturu i puni je dvaput. Ako se napravi jednom, poziv treba biti kraći.
- **Mjerenje:** 2026-12-24, PC-1, put `fragment`, Release, `smoke_gpu_compare --samo gpu`, 10 krugova naizmjenično poslije zagrijavanja. **Na bateriji i u Low Power Modu**, pa vrijedi samo odnos
  prije / sada, ne apsolutna vremena. Prije: `GpuSolver.cpp` iz `e4c497e`; sada: `a3bf961`. `setObstacles` je prosjek poziva, jer samo neki otkriju ćeliju.

| Slučaj | Prije, ms (min do max) | Sada, ms (min do max) | S | Δ |
| :--- | ---: | ---: | ---: | ---: |
| zgrada, `setObstacles` | 22,45 (21,37 do 23,24) | 20,92 (20,29 do 22,11) | 1,07 | 6,8 % |
| 128³ pomična prepreka, `setObstacles` | 16,11 (14,89 do 17,21) | 15,11 (13,97 do 15,88) | 1,07 | 6,3 % |
| zgrada, korak | 20,89 (20,22 do 21,74) | 21,96 (20,63 do 22,55) | 0,95 | -5,1 % |
| 128³ pomična prepreka, korak | 15,54 (14,69 do 17,55) | 14,99 (14,04 do 16,12) | 1,04 | 3,5 % |

- **Zaključak:** mali dobitak u `setObstacles`, a rasponi se djelimično preklapaju. Kod koraka nije mijenjan, pa su -5 i +3,5 % šum; dobitak od 7 % je istog reda. Izmjena ostaje jer uklanja nepotreban posao, a ne zbog dokazanog ubrzanja.
- **Dijelovi `setObstacles`** (zgrada, 3 pokretanja, čekanje GPU-a poslije svakog dijela, medijan): petlja po ćelijama na CPU-u 3,1 ms, upis ćelija 4,0, brzina i dim u zidovima 3,6. Kad se otkrije ćelija (45 od 144
  poziva) još: petlje na CPU-u 7,3, **nova tekstura s nulama 5,6 (sada uklonjeno)**, upis 4,2, shaderi 3,8. Najviše bi donijelo raditi samo na dijelu mreže oko prepreke; nije urađeno.
- **Nije izmjereno:** na punjaču, put `compute` i PC-2.

### GPU-011: `setObstacles` samo oko promjene (D38): ZADRŽATI

- **Hipoteza:** kad se pomjere vrata ili jedan predmet, promijeni se mali dio mreže, a `setObstacles` obrađuje i šalje sve ćelije (dijelovi: GPU-010). Ako radi samo u kvadru oko promjene, treba biti višestruko kraći.
- **Mjerenje:** 2026-12-24, PC-1, put `fragment`, Release, na punjaču, Low Power Mode isključen, bez drugih prozora simulacije. `smoke_gpu_compare --samo gpu`, 10 krugova naizmjenično poslije zagrijavanja, zgrada 90 i 128³ 60
  koraka. Dvije odvojene izmjene, svaka prema prethodnoj. `setObstacles` je prosjek poziva s čekanjem GPU-a.

| Slučaj | Izmjena | Prije, ms (min do max) | Sada, ms (min do max) | S | Δ |
| :--- | :--- | ---: | ---: | ---: | ---: |
| zgrada, `setObstacles` | kvadar | 8,50 (8,45 do 9,37) | 3,21 (3,19 do 5,33) | **2,65** | 62,2 % |
| zgrada, `setObstacles` | pretraga bez grananja | 3,26 (3,23 do 3,28) | 2,35 (2,31 do 2,38) | **1,39** | 27,9 % |
| 128³ pomična prepreka, `setObstacles` | kvadar | 6,31 (6,20 do 8,53) | 2,76 (2,73 do 2,85) | **2,29** | 56,3 % |
| 128³ pomična prepreka, `setObstacles` | pretraga bez grananja | 2,80 (2,75 do 2,83) | 2,29 (2,26 do 2,36) | **1,22** | 18,2 % |
| zgrada, korak | kvadar | 16,24 (16,15 do 16,40) | 16,23 (16,14 do 17,03) | 1,00 | 0,1 % |
| 128³ pomična prepreka, korak | kvadar | 11,66 (11,59 do 12,83) | 11,71 (11,66 do 11,83) | 1,00 | -0,4 % |

- **S prema CPU-u s 10 niti** (ista sesija, CPU 60 koraka: korak 38,87 (36,68 do 41,22) ms, `setObstacles` 11,82 (10,32 do 12,52) ms): samo korak 2,39; korak s preprekama **2,05 → 2,73**. CPU `setObstacles` nije
  mijenjan, pa ovaj drugi broj ne poredi isti algoritam i to se mora navesti.
- **Tačnost:** `smoke_gpu_check` poredi oba načina poslije svakog poziva i koraka (klizanje sporije od ćelije, zaustavljanje, skok, ugao mreže, pojava i uklanjanje, porozno; oba SOR-a i multigrid): 0 od 9 541 800
  vrijednosti drugačije. S namjerno pogrešnim rubom test javi 468 065. L1 prema CPU-u na 64³ je isti kao prije.
- **Zašto kraće nego u GPU-010** (20,92 ms): tada je Mac bio u Low Power Modu, a uz to su radili i drugi prozori simulacije. Zato je „prije“ izmjereno ponovo.
- **Prozor zgrade:** priprema mreže prije `setObstacles` traje oko 0,5 ms (jedno pokretanje), pa tu nije mijenjano ništa.
- **Nije izmjereno:** put `compute` i PC-2, gdje je `setObstacles` trajao 11 do 14 ms.

### GPU-012: stalan korak od 1/30 s u prozoru zgrade (D39, izgled, ne brzina)

- **Provjera:** 2026-12-25, PC-1, `smoke_gpu_viz` bez miša, `SMOKE_BUILDING_LOG=1`, prosjek preko 23 do 26 s. Nije mjerenje po protokolu (1 do 2 pokretanja).

| Pogled | Verzija | Slika/s | Koraka/s |
| :--- | :--- | ---: | ---: |
| izvana | `dt` prati FPS | 32,4 i 32,2 | 32,4 i 32,2 |
| izvana | stalan `dt` | 35,1 i 38,4 | 29,9 i 30,0 |
| hodnik | `dt` prati FPS | 28,2 | 28,2 |
| hodnik | stalan `dt` | 26,5 | 29,9 |

- **Zaključak:** korak je 30 puta u sekundi i iznad i ispod 30 FPS. U hodniku zato ima nešto manje slika. S se ne mijenja.
- **Nije provjereno:** trza li kretanje na 60 i više FPS (PC-2).

### GPU-013: gradijent i zidovi u jednom prolazu (D40): ZADRŽATI

- **Hipoteza:** poslije oduzimanja gradijenta pritiska poseban prolaz ponovo čita i piše brzinu u svim ćelijama, a mijenja samo zidove i predmete. Ako ćelija zida sama izračuna novu brzinu svojih otvorenih susjeda, taj prolaz
  nije potreban. Takvih ćelija je malo, a jedno čitanje i pisanje cijelog polja otpada.
- **Mjerenje:** 2026-12-25, PC-1, put `fragment`, Release, na punjaču, Low Power Mode isključen. `smoke_gpu_compare --samo gpu --spojeno ne|da`, 10 krugova naizmjenično poslije zagrijavanja, zgrada 90 i 128³ 60 koraka.

| Slučaj | Dva prolaza, ms (min do max) | Jedan prolaz, ms (min do max) | S | Δ |
| :--- | ---: | ---: | ---: | ---: |
| zgrada | 16,25 (16,04 do 16,36) | 15,27 (15,06 do 15,38) | **1,06** | 6,0 % |
| zgrada, SOR preskače zidove | 16,30 (16,19 do 16,54) | 15,26 (15,13 do 15,66) | **1,07** | 6,4 % |
| 128³, pomična prepreka | 11,71 (11,68 do 11,88) | 11,02 (10,93 do 11,20) | **1,06** | 5,9 % |

- **S prema CPU-u s 10 niti** (ista sesija, CPU 40,09 (34,04 do 41,51) ms): 2,47 → **2,63**. CPU se u sesiji mnogo mijenjao, pa je pouzdaniji odnos dva GPU načina.
- **Tačnost:** `smoke_gpu_check` poredi oba načina poslije svakog koraka, s pomičnim i poroznim preprekama: 0 od 9 541 800 vrijednosti drugačije. Drugi drajver smije drugačije zaokružiti, pa test dopušta 1e-4 najveće
  gustine; gradijent namjerno umanjen za 1 % ne prođe (razlika 3,4e-3 pri gustini 4,98). L1 prema CPU-u je isti kao prije.
- **Bez prepreka** se ništa ne mijenja, jer tog prolaza ni prije nije bilo.
- **Nije izmjereno:** put `compute` i PC-2.

### GPU-014: provjetravanje sobe i zbir dima (izgled i tačnost, ne brzina)

- **Dugme `Provjetri sobu`:** 2026-12-25, PC-1, `smoke_gpu_viz`, `dt` 1/30 s, `SMOKE_BUILDING_AIR=1200` (klik poslije 40 s), vatra gori, po jedno pokretanje. Dim u kuhinji: pri kliku 88 603; 20 s poslije 70 691, a bez klika 117 556 (-40 %).
- **Zbir dima:** zgrada poslije 40 s punjenja, zatim izvori ugašeni, prozori zatvoreni, bez blijedjenja. Zbir gustine otvorenih ćelija prema početku (287 138), po jedno pokretanje, privremeni program (nije sačuvan):

| Slučaj | 5 s | 10 s | 20 s |
| :--- | ---: | ---: | ---: |
| bez ventilatora, `dt` 1/30 s | -1,0 % | -1,0 % | -0,3 % |
| ventilator 6 m/s, `dt` 1/30 s | +1,2 % | +3,6 % | **+8,7 %** |
| isto, 8 ciklusa pritiska umjesto 1 | +1,0 % | +3,2 % | +8,4 % |
| isto, `dt` 1/60 s | +3,1 % | +6,5 % | +15,8 % |
| isto, `dt` 1/15 s | +1,1 % | -0,3 % | -1,7 % |
| isto, bez pojačanja vrtloga | +6,0 % | +14,4 % | +32,2 % |

- **Zaključak:** ne smije rasti, jer ništa ne dodaje dim. Tačniji pritisak ne pomaže, a više koraka za isto vrijeme pogorša, pa je najvjerovatniji uzrok sama advekcija (semi-Lagrange ne čuva zbir). To nije posebno dokazano.
  Glavni ulaz je otvoren, pa dio dima može i izaći; stvarni rast zato može biti i veći.

### GPU-015: D38 i D40 na Windowsu, put `compute`, PC-2: ZADRŽATI oba

- **Pitanje:** GPU-011 i GPU-013 su izmjereni samo na PC-1 (put `fragment`). Vrijedi li dobitak i na RTX 4060 Ti s putem `compute`?
- **Mjerenje:** 2026-12-26 / Ermin (Claude CLI) / PC-2 (Ryzen 5 5500, RTX 4060 Ti, drajver 610.88, OpenGL 4.6), GNU 16.2.0, Release, plan napajanja High performance, kod `13d89dc`.
  `smoke_gpu_compare --scena zgrada --koraci 60`, 240x64x192, svaki način u svom procesu, 10 krugova naizmjenično poslije zagrijavanja. Korak je medijan koraka, `setObstacles` prosjek 40 poziva;
  u tabeli je medijan 10 pokretanja. Pozadinsko opterećenje nije posebno praćeno.

| Način | Korak, ms (min do max) | `setObstacles`, ms (min do max) |
| :--- | ---: | ---: |
| CPU, 6 niti | 67,80 (65,63 do 75,10) | 25,35 (24,74 do 29,11) |
| GPU, `--prepreke cijele --spojeno da` | 4,44 (4,41 do 4,51) | 13,93 (13,72 do 14,60) |
| GPU, `--prepreke dio --spojeno ne` | 4,75 (4,71 do 4,90) | 4,76 (4,58 do 4,95) |
| GPU, `--prepreke dio --spojeno da` (sada) | 4,37 (4,35 do 4,87) | 4,87 (4,60 do 5,74) |

- **D38 (`setObstacles` samo oko promjene):** 13,93 → 4,87 ms, S = **2,86**, Δ = 65,1 %. Rasponi se ne preklapaju.
- **D40 (gradijent i zidovi u jednom prolazu):** korak 4,75 → 4,37 ms, S = **1,09**, Δ = 7,9 %. Devet od deset pokretanja je ispod najbržeg starog (4,71); jedno je 4,87.
- **S prema CPU-u sa 6 niti:** samo korak 14,3 → **15,5** (D40). Korak s preprekama 5,1 → **10,1** (D38); CPU `setObstacles` i dalje radi na cijeloj mreži, pa se to mora navesti uz ovaj broj.
- **Tačnost:** `smoke_gpu_check` kod 0 na oba puta; za D38 i D40 po 0 od 9 541 800 vrijednosti drugačije. `smoke_gpu_compare` kod 0 na oba puta (64³, 100 koraka: L1 najviše 3,2e-5 na kraju). Zgrada: L1 1,28e-6 na
  10. koraku i 0,102 na 30. (ograničenje kao i prije).
- **Zaključak:** oba dobitka vrijede i na PC-2, pa dijelove 2 (advekcija brzine) i 3 (sile) spajanja prolaza ima smisla probati.
- **Nije izmjereno:** D38 i D40 na drugim mrežama i put `fragment` po protokolu na PC-2. S po mrežama iz pregleda PR-a #22 (`e4c497e`) nije u `perf/results.csv`, jer minimum i maksimum nisu sačuvani.

### GPU-016: sile i zidovi u jednom prolazu (D41): ZADRŽATI

- **Hipoteza:** kao GPU-013. Poslije pojačanja vrtloga poseban prolaz kroz cijelu mrežu mijenja samo zidove i porozne ćelije. Ako ćelija zida sama izračuna novu brzinu svojih otvorenih susjeda, taj prolaz otpada.
- **Izmjena:** `confinement_solids.glsl` umjesto `confinement.glsl` + `solid_velocity.glsl`; formula je jednom napisana, u `confinement_rule.glsl`. Kad je `vorticityEps` = 0 ostaje stari način: `forces.glsl` bi za ćeliju zida računao
  ventilatore i zaklon za do šest susjeda, a sve naše scene imaju pojačanje vrtloga.
- **Mjerenje:** 2026-12-26 / Ermin (Claude CLI) / PC-2 (kao GPU-015), put `compute`. Prije: `13d89dc`; sada: ova izmjena. `smoke_gpu_compare --samo gpu --koraci 60`, 10 krugova naizmjenično poslije zagrijavanja.

| Slučaj, korak | Prije, ms (min do max) | Sada, ms (min do max) | S | Δ |
| :--- | ---: | ---: | ---: | ---: |
| zgrada | 4,37 (4,33 do 4,64) | 3,98 (3,94 do 4,18) | **1,10** | 8,9 % |
| 128³, pomična prepreka | 2,93 (2,90 do 2,96) | 2,63 (2,62 do 2,65) | **1,11** | 10,2 % |

- **Faza sile** (`--faze cekanje`, zgrada, po jedno pokretanje): 1,48 → 1,13 ms; ostale faze su iste do na šum.
- **S prema CPU-u sa 6 niti** (ista sesija, CPU korak 68,37 (66,84 do 72,57) ms, `setObstacles` 25,52 ms): samo korak 15,7 → **17,2**, korak s preprekama 10,3 → **10,8** (CPU `setObstacles` radi na cijeloj mreži).
- **Tačnost:** `smoke_gpu_check` kod 0 na oba puta, 0 od 9 541 800 vrijednosti drugačije nego u odvojenim prolazima (pomične i porozne prepreke). Brzina namjerno umanjena za 1 % ne prođe (razlika 0,066 pri gustini 4,98). L1 prema CPU-u je
  isti kao prije.
- **Nije izmjereno:** PC-1 (M4) i put `fragment` po protokolu; tamo je provjerena samo tačnost na PC-2.

### GPU-017: advekcija brzine i zidovi u jednom prolazu (D42): ZADRŽATI

- **Hipoteza:** kao GPU-013 i GPU-016, za zadnji poseban prolaz u koraku. Dobitak može biti manji, jer ćelija zida mora za svakog otvorenog susjeda pratiti česticu unazad i interpolirati brzinu.
- **Izmjena:** `advect_velocity_solids.glsl` umjesto `advect_velocity.glsl` + `solid_velocity.glsl`.
- **Mjerenje:** 2026-12-26 / Ermin (Claude CLI) / PC-2 (kao GPU-015), put `compute`. Prije: `641c2d2` (D41); sada: ova izmjena. `smoke_gpu_compare --samo gpu --koraci 60`, 10 krugova naizmjenično poslije zagrijavanja.

| Slučaj, korak | Prije, ms (min do max) | Sada, ms (min do max) | S | Δ |
| :--- | ---: | ---: | ---: | ---: |
| zgrada | 3,99 (3,96 do 4,15) | 3,62 (3,59 do 3,64) | **1,10** | 9,4 % |
| 128³, pomična prepreka | 2,64 (2,63 do 2,66) | 2,39 (2,37 do 2,43) | **1,10** | 9,5 % |

- **S prema CPU-u sa 6 niti** (ista sesija, CPU korak 69,13 (68,41 do 73,63) ms, `setObstacles` 25,84 ms): samo korak 17,3 → **19,1**, korak s preprekama 10,7 → **11,3** (CPU `setObstacles` radi na cijeloj mreži).
- **Tačnost:** `smoke_gpu_check` kod 0 na oba puta, 0 od 9 541 800 vrijednosti drugačije. Brzina namjerno umanjena za 1 % ne prođe. L1 prema CPU-u je isti kao prije.
- **Zaključak:** bojazan da je praćenje unazad preskupo se na PC-2 nije potvrdila. Spajanje prolaza je ovim završeno (D40, D41, D42): korak zgrade na PC-2 je sa 4,75 (GPU-015, bez spajanja) došao na 3,62 ms, u različitim sesijama.
- **Nije izmjereno:** PC-1 (M4) i put `fragment` po protokolu; na PC-2 mu je provjerena samo tačnost.

### GPU-018: zgrada s ćelijom od 5 cm i provjera prozora na PC-2 (samo mjerenje)

- **Pitanje (tačka 5 u PR-u #22):** stiže li mnogo finija mreža 30 koraka u sekundi? Procjena je bila oko 40 ms po koraku, prije D40 do D42.
- **Mjerenje:** 2026-12-26 / Ermin (Claude CLI) / PC-2 (kao GPU-015), put `compute`, kod `4c6071d` s privremenom izmjenom `buildingGrid(0.05f)` u `smoke_gpu_compare` (nije sačuvana). 480x128x384 = 23,6 miliona ćelija,
  `--scena zgrada --koraci 30 --samo gpu`, 10 pokretanja poslije zagrijavanja:

| | medijan, ms (min do max) |
| :--- | ---: |
| korak | 27,08 (26,56 do 27,74) |
| `setObstacles` (prosjek 20 poziva) | 33,83 (32,97 do 38,26) |

- **Zaključak:** 8 puta više ćelija, korak 7,5 puta duži nego u GPU-017. Za 30 koraka u sekundi ima 33,3 ms, pa za crtanje ostaje oko 6 ms, a dok se vrata kreću `setObstacles` sam potroši sve. Mreža je dobra za mjerenje, ne za prozor.
- **Nije izmjereno:** CPU i S na toj mreži, zauzeće memorije kartice, tačnost prema CPU-u.
- **Prozor zgrade** (`smoke_gpu_viz`, monitor oko 75 Hz, vsync, po jedno pokretanje): izvana i u hodniku 75 slika/s i 30,0 koraka/s. Jedan korak zato stoji na ekranu naizmjenično 2 i 3 slike (27 i 40 ms); smeta li to, nije ocijenjeno.
  Protivpožarna vrata, 600 koraka po 1/30 s: u hodniku 1 415 dima kad se zatvore od 150. koraka, 9 217 kad su otvorena.

### GPU-019: D41 i D42 na Macu, put `fragment`, PC-1: ZADRŽATI oba

- **Pitanje:** GPU-016 i GPU-017 su izmjereni samo na PC-2 (put `compute`). Vrijedi li dobitak i na M4 s putem `fragment`?
- **Mjerenje:** 2026-12-26 / Adi (Claude CLI) / PC-1 (Apple M4, 10 niti), AppleClang, Release, na punjaču, Low Power Mode isključen. Četiri načina u zasebnim procesima, 10 krugova s rotiranim redoslijedom poslije zagrijavanja:
  `cc5d0e8 --spojeno ne`, `13d89dc` (D40), `641c2d2` (D40 + D41), `cc5d0e8` (D40 do D42). `smoke_gpu_compare --samo gpu`, zgrada 90 i 128³ 60 koraka. Korak, medijan 10 pokretanja, ms (min do max):

| Način | zgrada | 128³, pomična prepreka |
| :--- | ---: | ---: |
| bez spajanja (`--spojeno ne`) | 16,62 (16,55 do 16,81) | 11,99 (11,97 do 12,26) |
| D40 | 15,59 (15,52 do 16,08) | 11,32 (11,28 do 12,56) |
| D40 + D41 | 14,68 (14,63 do 15,96) | 10,65 (10,55 do 10,72) |
| D40 + D41 + D42 (sada) | 13,74 (13,66 do 13,84) | 9,87 (9,84 do 9,97) |

- **D41:** zgrada S = **1,06**, Δ = 5,8 %; 128³ S = 1,06, Δ = 6,0 %. Medijani se jasno razlikuju, ali po jedno sporo pokretanje (15,96 i 12,56) prelazi u raspon drugog načina.
- **D42:** zgrada S = **1,07**, Δ = 6,4 %; 128³ S = 1,08, Δ = 7,3 %. Rasponi se ne preklapaju.
- **Sva tri spajanja zajedno:** zgrada S = **1,21**, Δ = 17,3 %. Bez prepreka (128³, Jacobi i SOR) nema promjene, kako se i očekuje.
- **S prema CPU-u s 10 niti** (ista sesija, CPU korak 36,23 (35,86 do 37,78) ms, `setObstacles` CPU 10,05 i GPU 2,30 ms): samo korak 2,32 → **2,64**, korak s preprekama 2,58 → **2,89** (CPU `setObstacles` radi na cijeloj mreži).
- **Tačnost:** `smoke_gpu_check` i `smoke_gpu_compare` kod 0. D41 je isti bit po bit. **D42 na Macu nije:** 230 911 od 9 541 800 vrijednosti je drugačije, najviše 6,7e-6 pri najvećoj gustini 4,98 (granica testa je 1e-4 najveće gustine). Na PC-2 je bilo 0.
  Vjerovatno drajver u spojenom shaderu drugačije zaokruži praćenje unazad; to nije dokazano. L1 prema CPU-u na 64³ je najviše 2,5e-7 na 10. i 3,0e-5 na 100. koraku.
- **Nije izmjereno:** druge mreže.

### GPU-020: koliko ventilacioni kanali usporavaju korak (D43, D44), PC-2: NEMA MJERLJIVE RAZLIKE

- **Pitanje (korak 5 iz PR-a #22):** koliko koštaju pravilo za uglove (D44) i kanali s ventilatorima, trenjem i hlađenjem (D43)?
- **Mjerenje:** 2026-12-27 / Ermin (Claude CLI) / PC-2 (RTX 4060 Ti, Ryzen 5 5500), put `compute`, Release, kod kao `72effdb`. `smoke_gpu_compare --scena zgrada --koraci 90 --samo gpu --put compute --pritisak multigrid`,
  10 krugova naizmjenično poslije kruga zagrijavanja, prozor zatvoren. Medijan 10 pokretanja, ms (min do max):

| Varijanta | Korak | S | Δ |
| :--- | ---: | ---: | ---: |
| osnova (`--uglovi ne`) | 4,34 (4,18 do 4,55) | 1 | |
| samo D44 (`--uglovi da`) | 4,35 (4,20 do 4,46) | 1,00 | -0,2 % |
| `--kanal kruzenje` | 4,32 (4,23 do 4,62) | 1,00 | 0,3 % |
| `--kanal odvod` | 4,35 (4,28 do 4,84) | 1,00 | -0,3 % |

- **Zaključak:** razlike su manje od rasipanja, a rasponi se preklapaju. Zato `--faze` nije trebao.
- **Tačnost na istom kodu:** `smoke_gpu_check` kod 0 na oba puta, `smoke_gpu_duct` tačke 1 do 8 OK na 0,1 i 0,0667 m (put `compute`).
- **Nije izmjereno:** PC-1 (put `fragment`), finija mreža.

### GPU-021: dim se ne crta kad ga sigurno nema, PC-2: ZADRŽATI

- **Hipoteza:** prazna zgrada ne treba prolaz za svjetlo ni zrake kroz cijelu kutiju. S vatrom se ne očekuje dobitak.
- **Izmjena:** `BuildingScene` ne crta dim od `Reset` (ili promjene mreže) dok prvi izvor ne počne emitovati. Zavisi samo od postavki izvora, pa procesor ne čeka GPU. Simulacija radi i dalje.
- **Mjerenje:** 2026-12-27 / Ermin (Claude CLI) / PC-2, `SMOKE_GPU_MEASURE=10`, način `half_light1` (zadani), 1280x720, 3 pokretanja naizmjenično. "Prije" je isti program sa `SMOKE_BUILDING_DRAW_ALWAYS=1`.
  Cijela slika sa simulacijom, medijan tri medijana, ms (najmanje do najviše):

| Scena, pogled | Prije | Poslije | S | Δ |
| :--- | ---: | ---: | ---: | ---: |
| prazna, hodnik | 6,49 (5,82 do 8,09) | 5,75 (5,28 do 6,97) | **1,13** | 11,4 % |
| prazna, izvana | 6,42 (5,77 do 7,62) | 5,59 (5,12 do 6,84) | **1,15** | 13,0 % |
| vatra, hodnik | 6,59 (6,04 do 7,63) | 6,89 (6,05 do 7,82) | 0,96 | -4,5 % |
| vatra, izvana | 6,42 (5,84 do 7,75) | 6,50 (5,82 do 7,74) | 0,99 | -1,2 % |

- **S vatrom:** isti kod se izvršava prije i poslije, pa je ta razlika rasipanje mjerenja. Raspon pojedinačnih slika se i kod prazne zgrade preklapa, ali su sva tri medijana poslije manja od sva tri prije.
- Bez simulacije (`frozen`), prazan hodnik: 1,85 → 1,12 ms.
- **Tačnost:** slika s preskakanjem i bez njega razlikuje se u 14 do 18 piksela van brojača FPS; dva pokretanja istog programa razlikuju se u 13 do 17.
- **Ispravka alata:** `SMOKE_GPU_MEASURE` sada isključuje vsync. Na monitoru od 75 Hz je bez toga svaka slika trajala 13,3 ms i razlika se nije vidjela.
- **Nije urađeno:** prepoznavanje da je dim kasnije nestao; poslije prvog izvora crta se do sljedećeg `Reset`. **Nije izmjereno:** PC-1.

### GPU-022: čitanje protoka kanala za panel, PC-2: ZADRŽATI (nije radi brzine)

- **Izmjena:** `TemperatureProbes` svakih 10 koraka kopira i brzinu u presjeku svakog kanala, bez čekanja GPU-a.
- **Mjerenje:** 2026-12-27 / Ermin (Claude CLI) / PC-2, `smoke_gpu_compare --scena zgrada --koraci 90 --samo gpu --put compute --pritisak multigrid --kanal odvod`, 10 krugova naizmjenično poslije zagrijavanja. Medijan (min do max), ms:
  prije (`2010dc3`) 4,23 (4,21 do 4,24), poslije 4,26 (4,23 do 4,28). S = 0,99, Δ = -0,6 %.
- **Zaključak:** cijena je oko 0,03 ms, a rasponi se preklapaju. Bez kanala se ništa ne čita.
- **Tačnost:** `smoke_gpu_duct` tačke 1 do 7 daju isti ispis kao prije, `smoke_gpu_check` kod 0.
