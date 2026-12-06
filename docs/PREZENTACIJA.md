# Dim u kući: kako radi (materijal za prezentaciju)

Ovaj dokument odgovara na četiri pitanja o vizualizaciji:

1. kako je dim spojen s rendererom,
2. kako ventilator pomjera dim,
3. kako dim izlazi kroz prozor,
4. kako dim udara u predmete koje pomjeramo.

Uz svaki odgovor su fajlovi i odluke gdje se može pogledati više. Brojevi su iz koda (zadane vrijednosti) ili iz
dokumenata u `docs/plan/`, gdje je zapisano kako su izmjereni ili izabrani.

Kratki pregled cijelog sistema:

```
  Solver/  (C++20, bez OpenGL-a)                   Integration/  (jedino mjesto koje zna oba)       Renderer/ (tuđi kod)
  ┌──────────────────────────────┐   gustina ρ    ┌─────────────────────────────────┐   crtanje   ┌──────────────────┐
  │ SmokeSolver::step()          │ ─────────────► │ Texture3D (3D tekstura, GL_R32F) │ ──────────► │ HDR bafer, bloom, │
  │  izvor → sile → advekcija →  │   bez kopije   │ VolumeRaymarchPass (shader)      │             │ tone mapping      │
  │  projekcija → advekcija ρ,T  │                │ HouseScene: kuća, namještaj,     │             └──────────────────┘
  │  (OpenMP niti, D26)          │ ◄───────────── │ izvori, ventilatori, prozori     │
  └──────────────────────────────┘ prepreke, sile └─────────────────────────────────┘
```

---

## 1. Kako je dim spojen s rendererom

### 1.1 Šta je "dim" u našem programu

Dim je **polje brojeva na mreži ćelija** (Eulerov pristup, [Stam99], [Fedkiw01]). Prostor je kvadar podijeljen na
`nx × ny × nz` kockica. Svaka ćelija u svom centru čuva:

| Veličina | Značenje | Ko je mijenja |
| :--- | :--- | :--- |
| `ρ` (density) | koliko dima ima u ćeliji | izvor dodaje, advekcija nosi, prozor i blijeđenje gase |
| `T` (temperature) | koliko je zrak topliji od okoline | izvor dodaje; topao zrak se diže (uzgon) |
| `u, v, w` | brzina zraka | uzgon, ventilator, vrtlozi, projekcija |
| `p` (pressure) | pritisak | projekcija: popravlja brzinu tako da zrak nigdje ne nestaje ni ne gomila se |

Dim **nema čestica ni oblika**. Ono što vidimo na ekranu je samo polje `ρ` nacrtano kao magla (odjeljak 1.4).
Polja su `float`, jedan niz po veličini, s ghost slojem od jedne ćelije oko mreže za rubne uslove
(ARCHITECTURE.md, odjeljak 3; `Solver/include/smoke/Field3D.h`).

### 1.2 Kako se dim stvara: izvor

Izvor je **kugla** u kojoj se svaki korak doda malo dima i toplote (`Solver/src/stages/Sources.cpp`,
`addSphereSlab`; isto kao `add_source` u [Stam03]):

```
za svaku ćeliju unutar kugle:   ρ += dt · densityRate,   T += dt · temperatureRate
```

- **Meka ivica (D23):** blizu ruba kugle jačina pada glatko, po `3t² − 2t³`, umjesto naglo. Zato izvor ne izgleda
  kao oštra lopta. U kući je `softEdge = 0.7`.
- **Više izvora (D22):** do 8 izvora, i svaki se doda na isti način.
- **Tajmer (D24):** izvor se gasi poslije zadanog broja sekundi **simuliranog** vremena. Dim koji je već u zraku
  ostaje i solver ga dalje nosi.
- U kući izvor ima poluprečnik 0.25 m, jačinu 25 (gustina po sekundi) i toplotu 10
  (`Integration/include/smokeviz/SceneObject.h`, `SourceSettings`). Vrijednosti su izabrane na snimcima kuće.

Odmah poslije izvora dolazi **uzgon**, sila prema gore ([Fedkiw01], jedn. 8; MATH.md, odjeljak 3):
`v += dt · (−α·ρ + β·(T − T_amb))`. Topao zrak se diže i nosi dim sa sobom, a težak dim ga malo koči.
U kući je `β = 30` i `dt = 1/15 s` (D23, `HouseScene::Setup`), jer je kuća duga oko 190 ćelija, a solver radi u
jedinicama ćelije (D4).

### 1.3 Jedan korak simulacije

Svaki frejm vizualizacija pozove `SmokeSolver::step()` tačno jednom, sa fiksnim `dt` (odluka D17; fiksan `dt` znači da
isti ulaz uvijek daje isti izlaz). Korak ima pet faza (MATH.md, odjeljak 2):

1. **izvor**: dodaj dim i toplotu,
2. **sile**: uzgon, ventilatori (odjeljak 2 ovog dokumenta) i vrtlozi (vorticity confinement),
3. **advekcija brzine**: zrak nosi sam sebe,
4. **projekcija**: riješi pritisak (red-black SOR, 6 iteracija, topli start, D20) i oduzmi njegov gradijent, pa
   zrak nigdje ne nestaje ni ne gomila se,
5. **advekcija dima i toplote**: novom brzinom.

**Advekcija** je semi-Lagrangeova ([Stam99]): za svaku ćeliju se pita "odakle je zrak došao?", pa se uzme stara
vrijednost s tog mjesta, uz trilinearnu interpolaciju iz 8 okolnih ćelija:

```
ρ_novo(x) = ρ_staro( x − dt · u(x) )
```

Zbog toga simulacija ne može "eksplodirati" ni za veliki `dt`.

Korak radi na 6 niti (OpenMP, odluka D26; jedna nit po fizičkom jezgru). Mreža je podijeljena po slojevima `k`, a
rezultat je bit po bit isti kao na jednoj niti.

### 1.4 Kako dim dođe do ekrana

Renderer (OpenGL, tuđi kod) ne zna da dim postoji. Sve spajanje je u `Integration/`: Solver ne vidi OpenGL, a
Renderer ne vidi Solver (ARCHITECTURE.md, odjeljci 1, 6 i 8).

Rendererova klasa `Scene` ima tri "kuke", a naša scena (`HouseScene`, `SmokeScene`, `SmokeVolume`) ih koristi ovako:

| Kuka | Šta radi naš kod |
| :--- | :--- |
| `OnUpdate` | `SyncSolverParams()` prepiše izvore i ventilatore iz scene (metri) u solver (relativne koordinate i ćelije/s), pa `solver.step()` |
| `OnPostRender` | poslije neprozirnih objekata (zidovi, namještaj): pošalje gustinu u 3D teksturu i nacrta dim |
| `OnImGuiRender` | panel "Smoke": izvori, ventilatori, prozori, namještaj, prikaz |

**Prenos gustine bez kopiranja** (`Integration/src/Texture3D.cpp`). Solver čuva polje s ghost slojem i
poravnatim redovima, pa ćelije unutrašnjosti nisu jedna do druge u memoriji. OpenGL-u kažemo stvarnu dužinu reda
(`GL_UNPACK_ROW_LENGTH = strideJ`) i broj redova po ravni (`GL_UNPACK_IMAGE_HEIGHT`). Tada `glTexSubImage3D` čita
gustinu **direktno iz niza solvera**. Tekstura je `GL_R32F`, isti `float` kao u solveru, pa drajver ništa ne pretvara.

**Crtanje: ray marching** (`Integration/shaders/volume_raymarch.frag`, po [Crane07], GPU Gems 3, pogl. 30). Za svaki
piksel:

1. zraka iz kamere kroz piksel se presiječe s kutijom dima (ulaz `t0`, izlaz `t1`),
2. dio zrake u kutiji se podijeli na N koraka; u svakom se pročita `ρ` iz 3D teksture,
3. **Beer-Lambertov zakon:** sloj debljine `ds` je neproziran `a = 1 − exp(−σ·ρ·ds)`. Prozirnost `T` se množi s
   `1 − a`, a boja dima se dodaje težinom `T·a`,
4. **sjena u dimu:** iz svakog uzorka nekoliko koraka prema svjetlu. Više dima na tom putu daje tamniji uzorak, pa
   dim ima osvijetljenu i tamnu stranu,
5. **zaklanjanje (D13):** shader pročita dubinu scene i prekine zraku na zidu ili namještaju. Zato predmet sakrije
   dim iza sebe.

`σ` ("gustina prikaza"), boja i broj koraka su **postavke prikaza**: mijenjaju izgled, ne simulaciju.

### 1.5 Kutija dima u kući

Kutija solvera je unutrašnjost kuće (12 × 3 × 9 m) i još **1.2 m zraka** sa sve četiri strane, zbog prozora
(odjeljak 3). Na zadanoj ćeliji od 0.075 m to je mreža **192 × 40 × 152**, oko 1.17 miliona ćelija
(`HouseScene.cpp`, `GridFor`). Rezolucija se bira u panelu: 0.10, 0.075 ili 0.06 m.

---

## 2. Ventilator: kako pomjera dim

### 2.1 Ideja

Navier-Stokesova jednačina ima član **vanjske sile** `f`, a solver ga dodaje kao `u ← u + dt·f`, kao uzgon
([Stam03], [Fedkiw01], odjeljak 4). Ventilator je takva sila, ali **samo u konusu ispred sebe**. Oblik te sile rad
ne daje, pa je ovo **naš model** (odluke D22 i D23; MATH.md, odjeljak 3, "Ventilator";
`Solver/src/stages/Forces.cpp`, `applyFansSlab`).

### 2.2 Formula

Ventilator ima centar lica `c`, smjer `n`, poluprečnik `R`, domet `L`, širenje `s`, ciljnu brzinu `V` i odziv `k`.
Za centar ćelije `p`:

```
a    = (p − c) · n                 udaljenost duž ose
r(a) = R + s · a                   konus: mlaz se širi
ako je 0 ≤ a ≤ L i ćelija je unutar konusa:
    cilj = V · (1 − a/L) · R / r(a)      slabi duž ose i kad se mlaz raširi
    un   = u · n                          koliko zrak već ide u smjeru ventilatora
    ako je un < cilj:   u ← u + min(1, dt·k) · (cilj − un) · n
```

Šta to znači u praksi:

- **Ventilator tjera zrak do ciljne brzine, ne ubrzava ga bez granice.** Pravi kućni ventilator puše nekoliko m/s.
  Zrak koji je već brži ne koči (`un ≥ cilj`, pa nema promjene).
- **Odziv `k`** određuje koliko brzo zrak dostigne cilj. Svaki korak se zatvori dio `dt·k` razlike.
- **Slabi s udaljenošću:** puna brzina je na licu, a nula na kraju dometa, pa na kraju konusa nema skoka.
- **Iza ventilatora** (`a < 0`) nema sile.
- **Ne puše kroz zidove (D23):** za svaku ćeliju se prođe pravac od lica ventilatora do nje, ćeliju po ćeliju. Ako
  na putu postoji čvrsta prepreka, ćelija se ne gura (`hiddenBySolid`).

Prva verzija (D22) je bila stalno ubrzanje bez cilja. U kući je uzgon bio jači i dim se skoro samo penjao, pa smo
prešli na ciljnu brzinu, i tek tada dim "stvarno ide u pravcu u kojem ventilator puše" (MATH.md, odjeljak 3).

### 2.3 Kako to mijenja kretanje dima

Ventilator **ne dira dim direktno**, nego samo brzinu zraka. Dim slijedi zrak preko advekcije (faza 5). Lanac je:

1. **faza 2 (sile):** u konusu ispred ventilatora brzina zraka raste prema cilju,
2. **faza 4 (projekcija):** pritisak popravi polje brzine tako da je bez divergencije. Zrak koji ventilator gura
   naprijed mora negdje otići i odnekud doći, pa projekcija napravi **kruženje**: zrak obilazi namještaj, prolazi
   kroz vrata i vraća se kroz ostatak kuće, a iza ventilatora se usisava,
3. **faza 5 (advekcija dima):** dim se nosi tom brzinom, pa ide duž ose ventilatora, skreće oko prepreka i
   kroz otvore.

Zato ventilator usmjeren prema prozoru izbacuje dim napolje (odjeljak 3), a ventilator prema vratima ga nosi u
susjednu sobu.

### 2.4 U sceni

- Zadano (`FanSettings`): poluprečnik 0.30 m, domet 6 m, širenje 0.20 po metru, brzina 3 m/s, odziv 4 1/s. Sve je
  izabrano vizuelno, a panel ih mijenja (brzina 0 do 8 m/s).
- Scena radi u metrima, a solver u ćelijama (D4): `SyncSolverParams` dijeli brzinu veličinom ćelije, pa
  3 m/s na ćeliji 0.075 m postaje 40 ćelija/s.
- **Prozirni plavi konus** pokazuje gdje ventilator puše (`BuildFanRegionMesh`).
- Dugmad "Usmjeri prema vratima" i "Usmjeri prema prozoru" (D23, D25) okreću ventilator prema najbližem otvoru.
- "Kućište je prepreka": tijelo ventilatora se voxelizira kao čvrsta prepreka (odjeljak 4).
- Do 8 ventilatora. Bez ventilatora je ovo isti kod kao prije (referenca bit po bit ista).

---

## 3. Prozori: kako dim izlazi i nestaje

### 3.1 Problem

Kutija solvera je **zatvorena**: zidovi kutije ne propuštaju zrak (D3). Ako bi kutija bila tačno kuća, dim ne bi
imao kuda izaći i kružio bi zauvijek. Otvaranje kutije (otvoreni rubni uslovi) bi mijenjalo projekciju i referentni
rezultat.

### 3.2 Rješenje: kuća u većoj kutiji, zrak oko nje (D23)

- Kutija je **veća od kuće za 1.2 m** sa svake strane (odjeljak 1.5).
- **Vanjski zidovi** su čvrste prepreke s **rupama na mjestima prozora**. Dok je prozor zatvoren, u rupi je
  **staklo** kao čvrsta prepreka debela kao zid. Tanje staklo (2 do 3 ćelije) povratni trag advekcije može
  "preskočiti", pa bi dim curio kroz zatvoren prozor (`HouseScene::BuildObstacleGrid`).
- Prozor se **otvara tako što se staklo ne voxelizira**: rupa u zidu postaje fluid i zrak kroz nju slobodno prolazi.
  Kućica "Prozori otvoreni" u panelu ponovo gradi prepreke.
- Vani, dalje od **0.65 m** od unutrašnje strane zida, sve ćelije su tipa **`Outflow`** (izlaz): zrak kroz njih
  struji normalno, ali se dim i toplota u njima **gase**.

### 3.3 Kako dim izlazi i kako nestaje

**Izlazi** zbog istog kretanja zraka kao i unutra: uzgon, ventilator i projekcija. Kada je prozor otvoren, rupa
u zidu je fluid, pa projekcija dopušta strujanje kroz nju i zrak (s dimom) izlazi iz sobe. Kutija je i dalje
zatvorena, pa koliko zraka izađe, toliko se kroz isti ili drugi otvor vrati, a sama projekcija se ne mijenja.
Najjače izbacivanje daje ventilator usmjeren prema prozoru ("Usmjeri prema prozoru").

**Nestaje** u `Outflow` ćelijama (`Solver/src/stages/Obstacles.cpp`, `applyOutflow`). Svaki korak:

```
ρ ← ρ / (1 + dt · a)                       a = 3 1/s (kOutflowRate)
T ← T_amb + (T − T_amb) / (1 + dt · a)
```

To je implicitni oblik "gašenja": ne može promijeniti znak ni prebaciti nulu, ma koliki bili `dt` i `a`. Uz `dt = 1/15 s`
gustina u tim ćelijama za jednu sekundu padne na oko 6 % (`(1/1.2)^15`), pa se dim koji izađe kroz prozor ne
nakuplja uz rub kutije. Vrijednosti 0.65 m
i 3 1/s su izabrane probom (OBSTACLES.md, odjeljak 10).

**Ostatak u kući (D25).** Kad nijedan izvor ne emituje, a prozori su otvoreni, dio dima i dalje kruži kroz kuću.
Zato tada sva gustina blijedi istim oblikom, `ρ ← ρ / (1 + dt·0.05)`, a gustina ispod 0.001 postaje 0
(`SmokeParams::fadeRate`, `fadeFloor`; disipacija iz [Stam99]). Gustina 1 padne na prag za oko 138 s
simuliranog vremena. Dok izvor radi, ovo je isključeno, pa se širenje dima ne mijenja. To je pojednostavljenje: dim
blijedi i daleko od prozora.

### 3.4 Kako znamo da radi

Panel mjeri srednju gustinu u tri kutije oko izabranog prozora: 0.5 m sobe ispred prozora, sam otvor i zrak vani.
Mjerenje iz OBSTACLES.md, odjeljak 11 (PC-2, ćelija 0.075 m, ventilator prema prozoru):

| frejm | soba | otvor | vani | prozor zatvoren: soba / otvor / vani |
| --: | --: | --: | --: | :-- |
| 100 (izvor radi) | 0.3119 | 0.1993 | 0.1403 | 0.3483 / 0 / 0 |
| 200 (izvor ugašen) | 0.0554 | 0.0623 | 0.0622 | 0.0686 / 0 / 0 |
| 300 | 0.0251 | 0.0217 | 0.0109 | 0.0212 / 0 / 0 |

Kod otvorenog prozora dim je i u otvoru i vani. Kod zatvorenog ga tamo nema (0), pa staklo ne propušta.
Testovi: `Solver/tests/test_d23.cpp`, `test_d25.cpp`.

---

## 4. Kolizija s predmetima koje pomjeramo

### 4.1 Od modela do ćelija: voxelizacija

Solver ne zna za trouglove. Svaki predmet (`.obj`) se pretvori u **tipove ćelija** (OBSTACLES.md, odjeljak 2;
`Solver/src/Voxelizer.cpp`):

1. **Površina:** za svaki trougao se nađu ćelije koje dodiruje. Test "dodiruje li trougao kocku?" je **teorem o
   razdvajajućoj osi** (Akenine-Möller, 2001, 13 osa).
2. **Unutrašnjost:** "poplava" izvana. Sve do čega se ne može doći izvana, a nije površina, je unutra.
3. **Tip:** `Solid` (puni predmet), `Shell` (samo ljuska, najmanje 2 ćelije debela) ili `Porous` (deka, propušta
   zrak, ali ga koči).

Isti `.obj` i **ista transformacija** daju i ono što se crta i ono o što dim udara (`SceneObject`), pa se to dvoje
ne može razići. Svi predmeti kuće (unutrašnji zidovi, vanjski zid s prozorima, namještaj, kućišta ventilatora) idu u
**jednu** mrežu prepreka (`HouseScene::BuildObstacleGrid`), a solver iz nje jednom napravi **kratke liste**: čvrste
ćelije, granične čvrste ćelije s fluidnim susjedima i porozne ćelije (D16).

**Zašto liste, a ne `if` u petljama (D16):** `if (ćelija je čvrsta)` u svakoj ćeliji bi pokvario vektorizaciju
glavnih jezgara. Ovako jezgra rade kao da prepreka nema, a poslije njih kratke petlje poprave samo ćelije sa liste
(oko 1% mreže).

### 4.2 Fizika nepomičnog predmeta

Površina predmeta se ponaša kao **zid usred mreže**: čvrsta ćelija uz fluid igra ulogu ghost ćelije
(OBSTACLES.md, odjeljak 4; `Obstacles.cpp`):

| Veličina | U graničnoj čvrstoj ćeliji | Rezultat |
| :--- | :--- | :--- |
| pritisak | srednja vrijednost fluidnih susjeda | pritisak ne gura kroz zid (∂p/∂n = 0) |
| brzina okomita na površinu | `−u` susjeda (odbijanje) | na samoj površini brzina je 0: zrak ne prolazi kroz predmet |
| brzina uz površinu | `+u` susjeda | zrak klizi uz predmet |
| dim i toplota | prije advekcije: srednja vrijednost susjeda; poslije: 0 | dim klizi uz površinu i nema ga u predmetu |

Prvo smo brzinu u predmetu postavljali na nulu, kako je pisalo u planu. Izmjereno je da tada dim "ulazi" u predmet i
nestaje (iznad kugle 0.0000004 umjesto 1207). Uzrok je centralna razlika: nula u čvrstoj ćeliji ne veže susjednu
fluidnu ćeliju. Odbijanje (kao na zidovima kutije) to rješava, pa dim obilazi kuglu (OBSTACLES.md, odjeljak 4).

### 4.3 Predmet koji se pomjera (D23)

Kad korisnik vuče namještaj mišem (`HouseScene::StartMove`, `AdvanceMove`), svaki frejm se dese tri stvari:

1. **Predmet se pomjeri** prema mišu, najviše 2 m/s (manje od dvije ćelije po koraku). Iz stvarnog pomaka se izračuna
   njegova brzina `U = pomak / dt`, pretvorena u ćelije/s.
2. **Ponovo se voxelizira samo taj predmet.** Sve ostalo (zidovi, drugi namještaj) je zapamćeno iz `StartMove`. Ćelije
   predmeta su označene kao "pokretne", s brzinom `U`.
3. **`setObstacles`** napravi nove liste. Za ćelije koje je predmet upravo **oslobodio** (`fillUncoveredCells`):
   brzina = brzina predmeta, a dim i toplota = prosjek susjeda, u do 4 prolaza. Inače bi iza predmeta ostala prazna
   "rupa" bez dima.

**Fizika pokretne površine.** Nepomična površina traži da je normalna brzina na njoj 0. Površina koja se kreće
brzinom `U` traži da je sredina između čvrste i fluidne ćelije jednaka `U`:

```
(u_čvrsta + u_fluid) / 2 = U      ⇒      u_čvrsta = 2U − u_fluid       (samo normalna komponenta)
```

Unutrašnjost predmeta ima brzinu `U` (`reflectVelocityIntoSolids`). Za `U = 0` formula je stara, bit po bit.

**Šta se vidi.** Projekcija sada mora poštovati površinu koja se kreće. Ispred predmeta raste pritisak i gura zrak (i
dim) naprijed i u stranu, a iza predmeta pada i usisava zrak za njim. Dim se zato **odgurne** ispred ormara koji
vučemo i **zavrtloži** iza njega, umjesto da prolazi kroz njega. Dim koji ostane u ćelijama koje predmet zauzme se
gubi. To je poznato ograničenje.

**Cijena.** Gruba provjera na PC-2: oko 10 ms po koraku dok se vuče, od toga manje od 1 ms voxelizacija, a ostalo
`setObstacles` (OBSTACLES.md, odjeljak 10). Kad se predmet zaustavi, prepreke se ponovo grade jednom, bez brzine.

### 4.4 Ograničenja

- Predmet je "stepenast" (cijele ćelije) i za oko jednu ćeliju deblji (konzervativna voxelizacija).
- Jedan pokretni predmet odjednom, bez rotacione brzine.
- Klizanje bez trenja: površina ne koči zrak uz sebe.
- Na 7.5 cm tanki dijelovi (noge stolice, 1 do 2 ćelije) samo grubo prate oblik.

Testovi: `Solver/tests/test_obstacles.cpp` (kugla, deka, determinizam, bez prepreka isto kao prije) i
`test_d23.cpp` (pokretna prepreka, prozori, otvoreni zrak).

---

## Izvori

- [Stam99] J. Stam, "Stable Fluids", SIGGRAPH 1999. Semi-Lagrangeova advekcija, projekcija, disipacija.
- [Stam03] J. Stam, "Real-Time Fluid Dynamics for Games", GDC 2003. `add_source`, `set_bnd`.
- [Fedkiw01] R. Fedkiw, J. Stam, H. W. Jensen, "Visual Simulation of Smoke", SIGGRAPH 2001. Uzgon (jedn. 8), vrtlozi (9 do 11).
- [Crane07] K. Crane, I. Llamas, S. Tariq, "Real-Time Simulation and Rendering of 3D Fluids", GPU Gems 3, pogl. 30. Ray marching.
- T. Akenine-Möller, "Fast 3D Triangle-Box Overlap Testing", 2001. Voxelizacija.
- Naši dokumenti: `docs/plan/MATH.md`, `OBSTACLES.md`, `ARCHITECTURE.md`, `PLAN.md` (odluke D13, D16, D17, D20 do D26),
  `Integration/README.md`.
