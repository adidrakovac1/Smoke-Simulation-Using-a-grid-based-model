# OBSTACLES: prepreke u kutiji s dimom (M-OBS)

Ovaj dokument objašnjava kako dim "vidi" predmete u kutiji: kako se mesh pretvara u ćelije, šta se s tim
ćelijama radi u koraku simulacije i zašto baš tako. Radni plan: [EXECUTION_PLAN.md](EXECUTION_PLAN.md), faza P4.
Odluka o dizajnu: D16 (PLAN.md). Kod: `Solver/include/smoke/Obstacles.h`, `ObjLoader.h`,
`Solver/src/Voxelizer.cpp`, `Solver/src/stages/Obstacles.cpp`, testovi u `Solver/tests/test_obstacles.cpp`.

Stanje (2026-11-11): solver dio je urađen i testiran, a spojen je i s rendererom (odjeljak 7).
Slike: `img/mobs_sphere_330.png`, `img/mobs_sphere_700.png`, `img/mobs_cube_700.png`, `img/mobs_blanket_700.png`.

---

## 1. Ideja u tri rečenice

1. Svaka ćelija mreže dobije **tip**: Fluid (zrak i dim), Solid (dio prepreke) ili Porous (propušta, ali koči).
2. Iz tih tipova se **jednom** naprave kratke liste: koje su ćelije čvrste, koje čvrste dodiruju fluid i koje su porozne.
3. Vektorizirana jezgra (Jacobi, advekcija, sile) ne znaju za prepreke i rade nad svim ćelijama kao prije; poslije
   njih kratke petlje prođu samo kroz liste i poprave vrijednosti u ćelijama prepreke.

**Zašto liste, a ne `if` u jezgrima (odluka D16).** `if (ćelija je čvrsta)` u unutrašnjoj petlji bi pokvario
vektorizaciju koju smo mjerili u M4 i koštao bi svaku ćeliju, i kad prepreka nema. Lista graničnih ćelija je mala
(površina predmeta, ne zapremina kutije), pa je trošak srazmjeran veličini prepreke. Bez prepreka u koraku ostaje
jedan `if` po fazi, izvan svih petlji, i rezultat je **bit po bit isti** kao prije (provjera u odjeljku 6).

---

## 2. Od mesha do ćelija

### 2.1 Učitavanje `.obj`

`smoke::loadObj` čita samo geometriju: linije `v x y z` (vrhovi) i `f ...` (plohe). Ploha s više od tri vrha se
dijeli u lepezu trouglova oko prvog vrha. Prihvata oblike `v/vt/vn` i negativne indekse (brojanje unazad od
zadnjeg pročitanog vrha). Normale, teksture i materijale preskače. Parser je naš, od stotinjak linija, da Solver
i dalje nema nijednu vanjsku biblioteku.

### 2.2 Koordinate

Mesh se solveru daje u **koordinatama kutije**: x, y i z od 0 do 1 duž svake ose, isto kao izvor dima
(`SmokeSource`). Solver ne zna gdje je kutija u sceni; pomjeranje, skaliranje i rotaciju predmeta radi strana
renderera i solveru preda već preračunate vrhove. Dio mesha izvan kutije se zanemaruje.

### 2.3 Voxelizacija: površina

"Voxelizacija" znači odrediti koje ćelije mesh zauzima. Prvi korak: za svaki trougao nađemo ćelije kroz koje
prolazi. Ćelija je kocka, pa je pitanje "da li trougao dodiruje kocku?".

Odgovor daje **teorem o razdvajajućoj osi** (Akenine-Möller, 2001): dva konveksna tijela se **ne** dodiruju tačno
onda kad postoji osa na kojoj se njihove "sjene" (projekcije) ne preklapaju. Za trougao i kocku dovoljno je
probati 13 osa: 3 ose kocke, normalu trougla i 9 vektorskih proizvoda (osa kocke × ivica trougla). Ako nijedna
ne razdvaja, dodiruju se.

Ovakva voxelizacija je **konzervativna**: označi svaku ćeliju koju površina makar okrzne. Zato je voxelizirani
predmet malo deblji od pravog, za oko pola do jedne ćelije.

### 2.4 Voxelizacija: unutrašnjost ("poplava")

Površina je samo ljuska. Unutrašnjost nalazimo **poplavom izvana**: krenemo od sloja ćelija oko kutije (sigurno
je vani) i širimo se na susjede koji nisu površina. Sve do čega poplava ne dođe, zatvoreno je površinom, dakle je
unutra.

Ako mesh ima rupu, poplava uđe kroz nju i unutrašnjosti nema; ostaje samo ljuska. To nije greška nego svojstvo:
funkcija vraća `closed = false`, pa pozivalac zna.

### 2.5 Tri načina (`ObstacleMode`)

| Način | Šta označi | Za šta |
| :--- | :--- | :--- |
| `Solid` | površinu i unutrašnjost, kao Solid | puni predmeti (kugla, kocka); traži zatvoren mesh |
| `Shell` | samo površinu, kao Solid | tanke stvari i otvoreni meshevi (ploča, posuda) |
| `Porous` | kao `Solid`, ali ćelije postaju Porous | deka, mreža, filter; otvorena ploha daje samo svoju površinu |

`shellHalfThickness` zadaje debljinu ljuske: 0.5 označi samo ćelije koje površina dodiruje, 1.0 daje ljusku
debelu najmanje dvije ćelije (vidi "Poznata slabost" u odjeljku 5).

### 2.6 Izmjereno (2026-11-11, 32³, g++ 16.2.0)

| Predmet | Označeno ćelija | Analitička zapremina | Odnos |
| :--- | ---: | ---: | ---: |
| Kocka stranice 15.36 ćelija | 4096 (16³) | 3623.9 | 1.13 |
| Kugla poluprečnika 8 ćelija | 2750 | 2144.7 | 1.28 |

Višak je onaj konzervativni sloj: kod kugle odgovara oko 0.7 ćelije većem poluprečniku. Na finijoj mreži isti
predmet ima relativno manji višak, jer je sloj i dalje debeo oko jedne ćelije.

---

## 3. Rijetke liste

`buildObstacleLists` (interno, `Solver/src/stages/ObstacleLists.h`) iz tipova ćelija jednom napravi:

| Lista | Šta sadrži | Ko je koristi |
| :--- | :--- | :--- |
| `solid` | sve čvrste ćelije | brisanje dima i temperature |
| `boundarySolid` | čvrste ćelije koje dodiruju bar jednu ćeliju koja nije čvrsta | pritisak, brzina, gustina uz površinu |
| `neighbour`, `neighbourAxis` | za svaku graničnu ćeliju: njeni susjedi koji nisu čvrsti i duž koje ose leže | isto |
| `porous` | sve porozne ćelije | otpor i filtriranje |

Brojevi u listama su indeksi u nizu floatova polja (`Field3D::index`), pa ista lista vrijedi za svako polje iste mreže.
Liste se prave u `SmokeSolver::setObstacles` i žive dok se prepreke ne promijene; `resize()` ih briše.

---

## 4. Fizika: šta se radi u koraku

Uzor za sve je ono što solver već radi na zidovima kutije (`setBoundary`, [Stam03] `set_bnd`): ghost ćelija iza
zida dobije vrijednost koja daje željeni uslov **na samom zidu**. Površina prepreke je isti takav zid, samo usred
mreže, a ulogu ghost ćelije igra čvrsta ćelija uz fluid.

| Veličina | Na zidu kutije (postojeće) | Na površini prepreke (novo) | Uslov koji se time dobije |
| :--- | :--- | :--- | :--- |
| Pritisak | ghost = unutrašnji susjed | čvrsta = srednja vrijednost fluidnih susjeda (`extendIntoSolids`) | ∂p/∂n = 0: pritisak ne gura kroz zid |
| Brzina, komponenta okomita na površinu | ghost = −susjed | čvrsta = −susjed (`reflectVelocityIntoSolids`) | brzina na samoj površini je 0: nema protoka kroz nju |
| Brzina, ostale komponente | ghost = susjed | čvrsta = susjed | klizanje uz površinu bez kočenja |
| Gustina i temperatura | ghost = susjed | prije advekcije: čvrsta = srednja vrijednost susjeda; poslije: 0 | dim klizi uz površinu, a u prepreci ga nema |

Čvrsta ćelija na ivici ili uglu predmeta ima više fluidnih susjeda; tada uzima srednju vrijednost onoga što svaki
susjed traži. Duboko u prepreci brzina je 0.

**Gdje u koraku** (`SmokeSolver::step`):

1. Izvor, pa brisanje dima u čvrstim ćelijama (izvor može zahvatiti prepreku).
2. Sile, pa otpor u poroznim ćelijama i brzina u čvrstim.
3. Advekcija brzine, pa opet brzina u čvrstim.
4. Projekcija: poslije **svake** Jacobi iteracije pritisak se prenese u granične čvrste ćelije; poslije oduzimanja
   gradijenta brzina u čvrstim se postavi ponovo.
5. Prije advekcije gustine: gustina i temperatura se prenesu u granične čvrste ćelije. Poslije: brisanje u čvrstim
   i filtriranje u poroznim.

**Porozne ćelije** su za pritisak obični fluid. Dobijaju silu otpora srazmjernu brzini, du/dt = −σ·u, riješenu
implicitno: `u ← u / (1 + dt·σ)`. Taj oblik ne može promijeniti smjer brzine ni "eksplodirati", ma koliki bili
`dt` i `σ`. Dim se opcionalno filtrira istim oblikom: `ρ ← ρ / (1 + dt·φ)`. Sa σ = φ = 0 porozna ćelija je
potpuno isto što i fluid (test to provjerava: ista masa do zadnjeg bita).

### Odstupanje od plana: brzina se odbija, ne postavlja na nulu

EXECUTION_PLAN.md (P4, tačka 2) kaže: "Brzina u solid ćelijama je nula". **To je prvo i urađeno, i izmjereno je
da ne radi.** Scenarij: 32³, izvor pri dnu, kugla poluprečnika 5.4 ćelije na sredini, 600 koraka.

| Pravilo za brzinu u čvrstim ćelijama | Dim pored kugle (na njenoj visini) | Dim iznad kugle |
| :--- | ---: | ---: |
| bez kugle (poređenje) | | 1207.1 |
| nula (kako piše u planu) | 12.6 | 0.0000004 |
| odbijanje, kao na zidu kutije | 822.5 | 0.026 (poslije 1200 koraka: 1226.6) |

**Zašto nula ne radi.** Na našoj mreži su sve veličine u središtu ćelije, a divergencija je centralna razlika:
`div(i) = (u(i+1) − u(i−1)) / 2`. Ako je `i+1` čvrsta ćelija s nulom, projekcija iz uslova `div(i) = 0` izvede
`u(i−1) = 0`. Time je ograničena ćelija **dvije** ćelije od prepreke, a ćelija `i`, ona koja prepreku dodiruje,
ostaje slobodna. Ona može imati brzinu pravo u prepreku, dim se tamo nagura i izgubi.

S odbijanjem je `u(čvrsta) = −u(i)`, pa je brzina na površini (sredina između te dvije ćelije) tačno 0, a ćelija
uz prepreku je vezana za svoju čvrstu susjedu. Zidovi kutije rade isto od početka, zato tamo problema nije bilo.

Ovo je izmjena u okviru D16 (liste, netaknuta jezgra), ali mijenja jednu rečenicu odobrenog plana, pa se
**potvrđuje na tački G3**. Test `smoke_goes_around_a_solid_sphere_instead_of_through_it` čuva granicu
(najmanje 100 pored kugle; staro pravilo daje 12.6).

**Masa.** U istom scenariju ukupna masa dima poslije 600 koraka je 3034 s kuglom prema 4056 bez nje (odnos 0.75).
Semi-Lagrangian advekcija ne čuva masu ni bez prepreka (test T10: oko 7% u 100 koraka), a uz prepreku se gubi još.
Koliki dio razlike otpada na samu površinu prepreke, nije razdvojeno.

---

## 5. Ograničenja i poznate slabosti

- **Tanka čvrsta ljuska.** Čvrsta ćelija koja ima fluid s obje strane (ljuska debela jednu ćeliju) dobije
  srednju vrijednost pritiska i brzine s obje strane, pa dvije strane "cure" jedna u drugu. Za tanke čvrste
  predmete treba `shellHalfThickness = 1.0` (najmanje dvije ćelije). Za porozne predmete ovo ne vrijedi, jer su
  one za pritisak fluid.
- **Stepenasta površina.** Predmet je sastavljen od cijelih ćelija; kosa ili zaobljena površina je "stepenice".
  Dim zato uz nju ne klizi savršeno glatko. Finija mreža to ublažava.
- **Predmet je deblji za oko jednu ćeliju** (konzervativna voxelizacija, odjeljak 2.6).
- **Klizanje bez trenja.** Tangencijalna brzina se kopira (kao na zidovima kutije), pa površina ne koči strujanje
  uz sebe.
- **Jedan par koeficijenata** (σ, φ) vrijedi za sve porozne ćelije u kutiji.
- **Jedna pokretna prepreka** odjednom, bez rotacione brzine (D23, odjeljak 10); ostale su nepomične.
- **Vrijednosti σ i φ nisu izmjerene ni preuzete iz literature**: to su parametri koje korisnik podešava
  (`TODO(measure)` ako zatreba fizički smisao, npr. propusnost stvarne tkanine).

---

## 6. Kako se provjerava

`Solver/tests/test_obstacles.cpp`, 10 testova (ukupno ih je sada 58):

| Test | Šta dokazuje |
| :--- | :--- |
| `obj_parser_reads_...`, `obj_parser_rejects_...` | parser: poligoni, oblici s kosom crtom, negativni indeksi; greška s brojem linije |
| `voxelized_box_and_sphere_volumes_...` | zapremina kocke i kugle prema analitičkoj (odjeljak 2.6) |
| `flood_fill_finds_the_inside_only_for_a_closed_mesh` | zatvoren mesh ima unutrašnjost, otvoren ne; načini Shell i Porous; debljina ljuske |
| `obstacle_lists_hold_...` | liste i `extendIntoSolids` na ručno zadanom primjeru |
| `solid_cells_keep_zero_velocity_and_no_smoke_...` | duboko u prepreci brzina 0; nigdje u prepreci dima; na površini normalna brzina 0; ghost slojevi ispravni |
| `smoke_goes_around_a_solid_sphere_...` | dim obilazi kuglu (odjeljak 4) |
| `a_porous_layer_slows_the_smoke_down` | masa iznad poroznog sloja poslije 300 koraka: 1007.5 bez otpora, 69.4 sa σ = 20, 0.037 uz φ = 20 |
| `obstacle_simulation_is_stable_and_deterministic` | 500 koraka bez NaN; dva pokretanja ista do bita; ispisuje hash za poređenje gradnji |
| `without_obstacles_the_result_is_bit_for_bit_unchanged` | prazna mreža prepreka i uklonjene prepreke ne mijenjaju ništa |

Uz to, bez prepreka referenca mora ostati ista do bita:

```
Solver\build\smoke_tests.exe
Solver\build\smoke_bench.exe --verify Solver\reference\serial_64_100steps_pc2.bin --grid 64 --steps 100
```

## 7. U rendereru

![Kugla, 330 koraka](img/mobs_sphere_330.png)

- **Jedan predmet, jedna transformacija.** `ObstacleObject` (`Integration/`) učita `.obj` našim parserom, svede ga
  na jediničnu veličinu oko središta i primijeni poziciju, veličinu i rotaciju iz panela. Iz istih vrhova nastaju
  trouglovi u koordinatama kutije (za voxelizaciju) i trouglovi u svjetskim koordinatama (za crtanje), pa se ono
  što se vidi i ono o što dim udara ne mogu razići. Zato se mesh ne crta kroz Rendererov Assimp učitavač, kako je
  pisalo u planu: Assimp bi isti fajl mogao učitati s drugačijim osama ili razmjerom.
- **Čvrst predmet** je običan neproziran objekat Renderera, pa upisuje dubinu.
- **Zaklanjanje (D13).** Shader dima za svaki piksel pročita dubinu scene, pretvori je u tačku u prostoru i tu
  prekine zraku. Tako predmet sakrije dim iza sebe, a dim ispred predmeta ostaje vidljiv.
- **Deka (porozno)** se ne crta u neprozirnom prolazu, jer bi sakrila dim koji kroz nju prolazi. Crta se poslije
  dima, poluprozirna, uz provjeru dubine, ali bez upisa.
- **Panel "Prepreka (.obj)":** dugmad Kugla, Kocka i Deka učitaju test mesheve iz `Integration/assets/`
  (pravi ih `tools/make_test_meshes.py`); može se upisati i putanja do drugog fajla. Voxelizacija se radi samo
  na dugme "Primijeni prepreku", ne dok se klizač pomjera. Promjena veličine mreže sama ponovi voxelizaciju.
- Poznato: predmet se crta s obje strane svakog trougla (svaki trougao je dodan u oba redoslijeda vrhova), da bude
  vidljiv bez obzira na to kako fajl reda vrhove.

Stanje 2026-11-11: gradnja bez AVX2 prolazi 58/58 i `--verify` je bit po bit isto; s AVX2 jezgrima `--verify` je
bit po bit isto, a hash gustine s preprekama je isti u obje gradnje.

Stanje 2026-11-12: Windows više ne blokira programe u `Solver/build`; AVX2 gradnja prolazi 58/58 i `--verify` je
bit po bit isto. Trošak prepreka je izmjeren (odjeljak 8).

## 8. Koliko prepreke koštaju (izmjereno 2026-11-12)

Puni unos s tabelama je u [PERF_LOG.md](PERF_LOG.md), odjeljak 9. Mjereno je po protokolu D10 (naizmjenične
runde, ista sesija) programom `smoke_bench --obstacle sphere|blanket`, koji ćelije označava formulom: kugla
poluprečnika 0.15 kutije u sredini, odnosno porozni sloj debeo dvije ćelije na visini 0.45.

- **Bez prepreka: trošak nije mjerljiv.** Sadašnji kod bez prepreka prema kodu od prije prepreka (`278a0c4`) je
  "šum" u svakoj fazi i na svakoj mreži, a rezultat je bit po bit isti. To je ono što D16 traži.
- **S preprekom: trošak cijelog koraka je ispod šuma mjerenja.** Na 64³ dvije sesije daju za kuglu procjenu oko
  3.6% sporije, a za deku 1.3% i 3.0%, ali je šum osnove bio 6 do 7% koraka (računar je bio u upotrebi), pa po
  D10 to nije dokazan trošak, nego gornja procjena.
- **Dokazano sporije** je samo brisanje dima po listi čvrstih ćelija u fazi izvora (128³, kugla od 29 464 ćelije:
  +0.068 ms na korak od oko 100 ms) i, u jednoj sesiji, Jacobi iteracija s kuglom na 64³ (+0.0027 ms po iteraciji,
  896 graničnih ćelija).

Zašto je trošak mali: kugla na 64³ ima 3648 čvrstih ćelija, od toga 896 graničnih, prema 262 144 ćelije mreže.
Petlje po listama diraju dakle oko 1% ćelija, dok jezgra (Jacobi, advekcija, sile) i dalje prolaze kroz sve.

Nije izmjereno: tih računar, trošak po ćeliji liste, predmeti koji zauzimaju veći dio kutije, i sama
voxelizacija (radi se jednom, izvan koraka).

---

## 9. Više objekata u jednoj kutiji: kuća (odluka D22, 2026-11-21)

- `voxelize()` dodaje ćelije u mrežu koja već postoji, pa se svi objekti scene kuće voxeliziraju u **jedan**
  `ObstacleGrid`: unutrašnji zidovi, sav namještaj (svaki sa svojim načinom: puni, ljuska ili porozni) i
  ventilatori kojima je uključeno "Kućište je prepreka". Zatim jedan `setObstacles` (`HouseScene::RebuildObstacles`).
- Vanjski zidovi, pod i plafon kuće se **ne** voxeliziraju: unutrašnjost kuće je tačno kutija solvera, a zidovi
  kutije su u solveru već čvrsti (odjeljak 4). Model kuće ih samo crta.
- Unutrašnji zidovi su debeli 0.25 m. Voxelizacija ih daje kao 4 do 5 čvrstih ćelija na ćeliji 0.10, 0.075 i
  0.06 m, a otvori vrata ostaju prohodni (provjera 2026-11-21 probnim programom koji učita svaki model kroz
  `loadObj` i voxelizira ga). To je iznad granice od dvije ćelije iz odjeljka 5.
- Svi modeli su zatvoreni kvadri (`tools/make_house_meshes.py`). Kvadri koji se preklapaju ne smetaju, jer se
  unutrašnjost puni "poplavom" izvana, a ne brojanjem presjeka (odjeljak 2.4).
- Prepreke se ponovo grade tek kad se pusti miš ili završi izmjena u panelu, ne dok se objekat vuče: na
  0.075 m to traje oko 85 ms (zidovi + 8 komada namještaja, log 2026-11-21).

---

## 10. Pokretna prepreka, prozori i otvoreni zrak (D23)

**Brzina površine.** Nepomičan zid traži da je normalna brzina na površini 0, pa čvrsta ćelija dobija `-u`.
Površina koja se kreće brzinom U traži da je sredina jednaka U: `(u_cvrsta + u_fluid) / 2 = U`, tj.
`u_cvrsta = 2U - u_fluid` (samo normalna komponenta; `reflectVelocityIntoSolids`). Unutrašnjost ima brzinu U.
Pritisak zato gura zrak ispred predmeta i vuče ga iza njega. Za U = 0 formula je stara, bit po bit.

**Vuča u kući** (`HouseScene::AdvanceMove`). Predmet prati miš najviše `m_moveSpeedLimit` (2 m/s, manje od dvije
ćelije po koraku; izabrano probom), a `U = pomak / dt`. Svaki korak se ponovo voxelizira samo taj predmet (voxelizer
radi samo u njegovom okviru), ostalo je zapamćeno. Ćelije koje predmet oslobodi dobijaju prosjek susjeda i brzinu
predmeta (`fillUncoveredCells`), inače bi iza njega ostala rupa. Dim u ćelijama koje predmet zauzme se gubi.

**Cijena.** Gruba provjera (PC-2, nije unos u PERF_LOG): oko 10 ms po koraku dok se vuče, od toga ispod 1 ms
voxelizacija, ostalo `setObstacles`. Nisu pomogli: preskakanje unutrašnjih ćelija i rezervisanje lista (i dalje 9 do 12 ms).

**Prozori.** Kutija solvera je kuća i još 1.2 m zraka sa sve četiri strane (oko 1.5 puta više ćelija). Vanjski zidovi
su prepreke s rupama. Dalje od 0.65 m od unutrašnje strane zida su `Outflow` ćelije: zrak prolazi, dim i toplota se
gase, `x *= 1 / (1 + dt * rate)`. Kutija ostaje zatvorena, pa se projekcija ne mijenja: zrak izlazi i ulazi kroz
prozore. Zatvoren prozor je staklo debelo kao zid; tanje (2 do 3 ćelije) povratni trag advekcije preskoči.

**Ograničenja.** Na 7.5 cm trag slijedi grubi oblik predmeta (noge stolice su jedna do dvije ćelije). Vrh kutije je
na visini plafona, pa se dim vani ne diže iznad 3 m. Vrijednosti 0.65 m i 3 1/s su izabrane probom.

Testovi: `Solver/tests/test_d23.cpp`.

---

## 11. Tajmer izvora i test prozora (D24)

**Tajmer.** `SourceSettings::Advance(dt)` se zove poslije svakog koraka (`HouseScene::StepSimulation`) i broji vrijeme
simulacije, ne stvarno vrijeme, pa je isti prolaz na svakom računaru isti. Emisija traje do koraka najbližeg zadanom
trajanju. Po isteku se gasi samo izvor: polja se ne diraju, dim se dalje kreće i blijedi. `Reset` i promjena
rezolucije vraćaju odbrojavanje na početak; u pauzi stoji.

**Test prozora.** Dugme "Test prozora" otvara prozore, gasi ostale izvore i ventilatore i postavlja jedan izvor (10 s)
i ventilator (1.2 m/s) prema drugom južnom prozoru, uz tamni dim i kameru vani. Plavi okvir je otvor u zidu. Panel
piše srednju gustinu u tri kutije s presjekom otvora: 0.5 m sobe ispred prozora, sam otvor (debljina zida) i zrak
vani do mjesta gdje počinje gašenje. "Zavrsi test" vraća prethodno stanje. Mjesta, brzina i trajanje su izabrani probom.

Izmjereno (PC-2, 2026-11-30, ćelija 0.075 m, `SMOKE_HOUSE_WINDOW=1 SMOKE_HOUSE_LOG=1`):

| frejm | soba | otvor | vani | zatvoreno: soba / otvor / vani |
|--:|--:|--:|--:|:--|
| 100 (izvor radi) | 0.3119 | 0.1993 | 0.1403 | 0.3483 / 0 / 0 |
| 200 (izvor ugašen) | 0.0554 | 0.0623 | 0.0622 | 0.0686 / 0 / 0 |
| 300 | 0.0251 | 0.0217 | 0.0109 | 0.0212 / 0 / 0 |
| 600 | 0.0212 | 0.0102 | 0.0083 | nije izmjereno |

Dio dima ostaje u sobi i kruži kroz kuću. Vani se gasi blizu zida, jer je pojas zraka širok samo 1.2 m.

---

## 12. Prozor u običnoj simulaciji i blijeđenje dima (D25)

**Prozor.** Režim "Test prozora" iz odjeljka 11 je uklonjen: gasio je korisnikove izvore i ventilatore, pa nije
potvrđivao običnu simulaciju. Okvir, kamera i mjerenje gustine (soba, otvor, vani) sada rade stalno, za bilo koji od
devet prozora. "Usmjeri prema prozoru" okreće ventilator prema najbližem prozoru sobe u kojoj stoji.

**Blijeđenje.** Kutija solvera je zatvorena, a dim se gasio samo u `Outflow` ćelijama, pa je ostatak kružio kućom.
`SmokeParams::fadeRate` poslije svakog koraka množi gustinu i toplotu s `1 / (1 + dt * a)` (disipacija, [Stam99]), a
gustina ispod `fadeFloor` postaje 0. Zadano isključeno. Kuća ga uključuje samo kad su prozori otvoreni i nijedan izvor
ne emituje, pa se širenje dok izvor radi ne mijenja. To je pojednostavljenje: dim blijedi i daleko od prozora.
Zadano a = 0.05 1/s i prag 0.001 su izabrani računom: gustina 1 pada na prag za oko ln(1000) / a = 138 s
simuliranog vremena, i bez izlaska kroz prozor. Izgled u sceni: nije izmjereno.

Testovi: `Solver/tests/test_d25.cpp`.
