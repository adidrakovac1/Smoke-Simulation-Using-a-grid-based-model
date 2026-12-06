"""Two more tabs of the profile page (tools/uprof_report.py): where SIMD and OpenMP are used, and the final version
measured on its own at 64^3, 96^3 and 128^3. Standard library only."""

import csv
import re
from pathlib import Path
from statistics import median

ST = "Solver/src/stages/"
# (group, title, file, regular expression of the first line, number of lines, status, text). Code and line numbers are
# read from the source when the page is made. Measured numbers are copied from docs/plan/PERF_LOG.md (entry named).
EXAMPLES = [
    # D26: OpenMP threads. Measured numbers: docs/plan/PERF_LOG.md, P-007.
    ("omp", "Cijeli korak je jedna paralelna regija", "Solver/src/SmokeSolver.cpp", r"^#pragma omp parallel num_threads", 9, "used",
     "<b>Šta:</b> <code>#pragma omp parallel</code> pokrene tim od T niti (zadano jedna po fizičkom jezgru, 6 na PC-2); svaka nit "
     "izvrši cijeli korak (<code>runStep</code>) nad svojim slojevima. Regija se otvara jednom po koraku, ne jednom po fazi: "
     "između faza niti se samo sačekaju na barijeri, kao u D19. <b>Odakle:</b> odluka D26 (prije D19 sa "
     "<code>std::thread</code>). <b>Veza:</b> zove je <code>SmokeSolver::step</code>; iste niti libgomp čuva između koraka. "
     "<b>Izmjereno</b> (PERF_LOG P-007, 6 niti): prema <code>std::thread</code> verziji razlika je u šumu (S = 0.99 / 1.09 / 1.09 na "
     "64³ / 96³ / 128³), a rezultat je bit po bit isti."),
    ("omp", "Podjela posla po slojevima k", "Solver/src/SmokeSolver.cpp", r"^serial::SlabRange slabOf", 4, "used",
     "<b>Šta:</b> nit <code>tid</code> od T dobija slojeve <code>[1 + tid·nz/T, 1 + (tid+1)·nz/T)</code>, isto kao "
     "<code>omp for schedule(static)</code>, ali napisano ručno, jer nit mora imati <b>isti</b> sloj u svakoj fazi (svoje "
     "ghost ćelije puni sama). <b>Veza:</b> svako jezgro faze dobije <code>SlabRange</code>; zato je rezultat bit po bit isti za svaki T."),
    ("omp", "Barijera između faza", ST + "Stages.h", r"^struct Team \{", 10, "used",
     "<b>Šta:</b> <code>#pragma omp barrier</code>: nijedna nit ne ide dalje dok sve ne stignu. Stoji tamo gdje sljedeće jezgro "
     "čita slojeve drugih niti (susjedi po k, advekcija čita bilo gdje). Ovo je \"orphaned\" barijera: u funkciji je, a veže "
     "se za regiju u kojoj je nit. <b>Veza:</b> <code>runStep</code>, red-black i Jacobi zovu <code>team.sync()</code>."),
    ("omp", "Jedna nit za serijski dio", "Solver/src/SmokeSolver.cpp", r"auto serialPart = ", 4, "used",
     "<b>Šta:</b> <code>#pragma omp single</code>: blok izvrši jedna nit, a na kraju je implicitna barijera, pa svi vide "
     "rezultat. Koristi se za zamjenu polja gustine i za prolaze po listama prepreka, koji idu fiksnim redom. <b>Odakle:</b> D26 "
     "(prije: <code>if (tid == 0)</code> + barijera)."),
    ("omp", "single u red-black rješavaču (s preprekama)", ST + "RedBlack.cpp", r"^#pragma omp single", 5, "used",
     "Poslije svake iteracije pritisak se prenese u ćelije prepreka (<code>extendIntoSolids</code>), pa ghost sloj. To radi jedna "
     "nit; izvršava se samo kad u kutiji ima prepreka (scena kuće), u mjerenju bez prepreka ne."),
    ("omp", "single u wavefront Jacobiju", ST + "JacobiWavefront.cpp", r"// D26: one thread swaps", 6, "other",
     "Radi u verziji D19 (Jacobi). Finalna verzija koristi red-black, pa ovaj dio <b>ne izvršava</b>."),
    ("omp", "OpenMP u CMake-u", "Solver/CMakeLists.txt", r"^find_package\(OpenMP", 20, "used",
     "<code>-fopenmp</code> uključuje niti i čita i <code>omp simd</code>. Runtime je <code>libgomp</code> iz GCC-a, na MinGW-u "
     "povezan statički, pa programu ne treba dodatni DLL. Bez OpenMP-a (npr. AppleClang) solver se i dalje gradi, a "
     "<code>CpuParallel</code> radi na jednoj niti."),
    ("omp", "Kopiranje reda u ghost sloj", ST + "Boundary.cpp", r"^inline void copyRow", 4, "used",
     "<b>Šta:</b> direktiva kaže kompajleru da iteracije smije izvršavati u grupama. <b>Odakle:</b> T8 iz laba, odluka D19 (<code>omp simd</code>, unutar jedne niti). "
     "<b>Veza:</b> zove je <code>setBoundarySlab</code> za y i z zidove. Ubrzanje same direktive nije izmjereno."),
    ("omp", "Isto, u wavefront Jacobiju", ST + "JacobiWavefront.cpp", r"^inline void copyRow", 4, "other",
     "Radi u verziji D19 (Jacobi). Finalna verzija koristi red-black, pa ovu petlju <b>ne izvršava</b>."),
    ("omp", "Red-black red: direktiva postoji, vektorizacije nema", ST + "RedBlackRows.inc", r"^SMOKE_NOINLINE void redBlackRow", 10, "no",
     "g++ uslovni upis pretvori u skok i prijavi <code>not vectorized: unsupported control flow in loop</code> (PERF_LOG P-005), "
     "pa jezgro pritiska u finalnoj verziji radi skalarno. Pouka: <b>direktiva nije dokaz vektorizacije</b>."),
    ("simd", "restrict: pokazivači se ne preklapaju", ST + "Projection.cpp", r"^void divergenceRow", 5, "used",
     "<b>Šta:</b> bez obećanja da se polja ne preklapaju kompajler mora provjeravati ili odustati. <b>Odakle:</b> T12. "
     "<b>Veza:</b> projekcija, prije rješavača pritiska. Cijeli set izmjena M4-007 u projekciji: 64³ S = 1.11 (šum na 128³). "
     "To mjerenje je za M4, ne za finalnu verziju."),
    ("simd", "Auto-vektorizacija advekcije + AVX2 po fajlu", ST + "AdvectionRows.inc", r"^SMOKE_NOINLINE void advectRow3", 13, "used",
     "<b>Šta:</b> tri polja dijele isti povratni trag; g++ računa 8 ćelija odjednom, a čitanja iz mreže ostaju pojedinačna "
     "(oponašani gather). <b>Odakle:</b> T16, M4-013 i M4-014. <b>Veza:</b> advekcija brzine. Izmjereno na M4: vektorizacija "
     "S = 1.40 (64³) i 1.43 (128³) za advekciju brzine; AVX2 povrh toga još S = 1.55 i 1.55."),
    ("simd", "Fuzija: gradijent pritiska i advekcija skalara", ST + "AdvectionRows.inc", r"^SMOKE_NOINLINE void correctAdvectRow2", 19, "used",
     "<b>Šta:</b> dva prolaza spojena u jedan, pa se brzina iz memorije čita jednom. <b>Odakle:</b> D19. <b>Veza:</b> završava projekciju "
     "i nosi gustinu i temperaturu. Izvor se prevodi dvaput, i sa <code>-mavx2</code>."),
    ("simd", "Maske bez grananja i vektorski korijen", ST + "ForcesRows.inc", r"^SMOKE_NOINLINE void confinementOutRow", 20, "used",
     "<b>Šta:</b> <code>p * x + (!p) * 1</code> umjesto <code>if</code>, pa petlja ostaje vektorska; <code>-fno-math-errno</code> dozvoljava "
     "vektorski <code>sqrt</code>. <b>Odakle:</b> T13, M4-018 do M4-020. <b>Veza:</b> vorticity confinement, faza sila. "
     "AVX2 povrh SSE na M4: sile 64³ S = 1.27; na 128³ S = 1.06."),
    ("simd", "AVX2 samo po fajlu", "Solver/CMakeLists.txt", r"if\(SMOKE_ENABLE_AVX2 AND NOT", 8, "used",
     "Samo fajlovi <code>*_avx2.cpp</code> dobijaju <code>-mavx2</code> (T16), bez FMA, pa je rezultat bit po bit isti."),
    ("simd", "Provjera procesora u toku rada", "Solver/src/CpuFeatures.cpp", r"__builtin_cpu_init\(\);", 2, "used",
     "Procesor bez AVX2 dobija rezervnu putanju (T15). Pozivaju je jezgra advekcije, sila i projekcije."),
    ("simd", "Ručne AVX2 intrinsics za Jacobi", ST + "Projection_avx2.cpp", r"^void jacobiSlabAvx2Intrinsics", 22, "no",
     "T9, M4-010. Bez dobitka prema kodu koji napravi kompajler (razlika 0.1 do 0.3 %), pa se <b>ne koristi</b>; ostaje zbog poređenja."),
    ("simd", "Ručni gather za advekciju", ST + "Advection_gather_avx2.cpp", r"^inline __m256 sample8", 10, "no",
     "T14, D19. Na ovom procesoru (Zen 3) oko 35 % <b>sporije</b> od oponašanog gathera (PERF_LOG P-004), pa je zadano <b>isključeno</b>."),
]


def code_examples(root):
    out = []
    for group, title, file, start, count, status, text in EXAMPLES:
        lines = (Path(root) / file).read_text(encoding="utf-8").splitlines()
        first = next((i for i, line in enumerate(lines) if re.search(start, line)), None)
        if first is None:
            raise SystemExit(f"uprof_report_extra: no line matches {start!r} in {file}")
        if lines[first - 1].startswith("template"):
            first, count = first - 1, count + 1
        out.append({"group": group, "title": title, "where": f"{file}:{first + 1}", "status": status, "text": text,
                    "code": "\n".join(lines[first:first + count])})
    return out


def load_levels(folder):
    """The rounds of perf/run_rounds.sh: per label, grid and stage the median of the round medians (protocol D10)."""
    folder = Path(folder)
    data, rounds = {}, {}
    for path in sorted(folder.glob("*_r*.csv")):
        label = re.sub(r"_r\d+$", "", path.stem)
        rounds[label] = rounds.get(label, 0) + 1
        with open(path, newline="", encoding="utf-8", errors="replace") as handle:
            for row in csv.DictReader(line for line in handle if not line.startswith("#")):
                key = (label, int(re.match(r"\d+", row["grid"]).group()), row["stage"])
                data.setdefault(key, []).append((float(row["median_ms"]), float(row["min_ms"]), float(row["max_ms"])))
    result = {}
    for (label, grid, stage), rows in data.items():
        medians = [r[0] for r in rows]
        result.setdefault(str(grid), {}).setdefault(label, {})[stage] = {
            "ms": median(medians), "min": min(r[1] for r in rows), "max": max(r[2] for r in rows),
            "lo": min(medians), "hi": max(medians)}
    quality = {}
    if (folder / "quality.csv").exists():
        for line in (folder / "quality.csv").read_text().splitlines():
            cells = line.split(",")
            quality[re.match(r"\d+", cells[0]).group()] = {"rms": float(cells[11]), "residual": float(cells[12])}
    return {"folder": folder.name, "rounds": rounds, "grids": result, "quality": quality}


CSS = """
:root { --final:#6d3fc4; }
@media (prefers-color-scheme: dark) { :root { --final:#b9a0f5; } }
nav { flex-wrap:wrap; }
/* The final version is marked by the colour of its text only: no boxes, borders or backgrounds. */
option, select.final option { color:var(--text); font-weight:400; }
option.final, select.final option.final, select.final, .seg button.final, .final, tr.final td { color:var(--final); }
.final, select.final, option.final { font-weight:600; }
.seg button.final.on { color:#fff; }
.st { float:right; margin-left:8px; } .st.used { color:var(--good); border-color:var(--good); } .st.no { color:var(--muted); }
.card pre { white-space:pre; max-height:330px; overflow:auto; } .cards.wide { grid-template-columns:repeat(auto-fill, minmax(min(560px, 100%), 1fr)); }
"""

HTML = """
<div class="tab" id="t-simd">
  <section><h2>Korištenje SIMD i OMP</h2>
    <p><b>SIMD</b>: jedna instrukcija obrađuje više brojeva (SSE do 4, AVX 8 floata). <b>OMP</b> (odluka D26): niti, tj. cijeli
    korak je jedna <code>#pragma omp parallel</code> regija, faze dijele <code>#pragma omp barrier</code>, serijski dijelovi su u
    <code>#pragma omp single</code>; uz to <code>#pragma omp simd</code> vektorizira petlje unutar jedne niti. Glavni SIMD finalne verzije
    je auto-vektorizacija sa AVX2 po fajlu.</p>
    <p class="small muted">Kod i brojevi linija su pročitani iz izvora pri pravljenju stranice.
    Ubrzanja S su iz <code>docs/plan/PERF_LOG.md</code>, izmjerena na verziji koju unos navodi.</p></section>
  <section><h2>Dokaz: širina instrukcija po funkciji</h2>
    <div class="row"><span>Mreža</span><span class="seg" id="simdGrid"></span></div>
    <p class="small muted">Iz profila <span class="final">Finalne optimizirane verzije</span>: koliko uzoraka vremena svake funkcije pada na instrukcije te širine.</p>
    <div class="scroll"><table id="simdTable"></table></div><div class="legend" id="simdLegend"></div></section>
  <section><h2>OMP</h2></section><div class="cards wide" id="ompCards"></div>
  <section><h2>SIMD</h2></section><div class="cards wide" id="simdCards"></div>
</div>
<div class="tab" id="t-levels">
  <section><h2>Testovi kroz sva tri nivoa</h2>
    <p><span class="final">Finalna optimizirana verzija</span>: red-black SOR (ω = 1.5, K = 6), topli start, 6 OpenMP niti (D26).
    Uz nju su, na 64³ i 128³, i dvije stare verzije: <b>Naivna</b> (M3 kod bez vektorizacije) i <b>M3 + auto-vektorizacija</b>
    (isti kod, zadane opcije kompajlera), izmjerene u istoj sesiji.</p><p class="small muted" id="lvNote"></p></section>
  <div class="cards" id="lvCards"></div>
  <section><h2>Stare verzije uz finalnu (64³ i 128³)</h2>
    <p class="small muted">Ista sesija, isti protokol. Ubrzanje S = vrijeme stare verzije / vrijeme finalne; Δ = koliko je vremena
    koraka finalna uštedjela. Stare verzije rade na jednoj niti i rješavaju pritisak referentnim Jacobijem (K = 40, od nule).</p>
    <div class="cards" id="lvOldCards"></div><div class="scroll"><table id="lvOld"></table></div></section>
  <section><h2>Vrijeme po fazama koraka</h2><p class="small muted">ms po koraku (udio u koraku).</p>
    <div class="scroll"><table id="lvStages"></table></div></section>
  <section><h2>Skaliranje s brojem niti</h2>
    <p class="small muted">Ista verzija s 1 do 12 niti. Ubrzanje je prema njoj samoj s 1 niti; efikasnost je ubrzanje podijeljeno brojem
    niti. Računar ima 6 jezgara i 12 hardverskih niti.</p><div class="scroll"><table id="lvThreads"></table></div></section>
  <section><h2>Skaliranje s veličinom mreže</h2>
    <p class="small muted">Da je svaka ćelija jednako skupa na svakoj mreži, ns po ćeliji bi bilo isto u sva tri reda.</p>
    <div class="scroll"><table id="lvCells"></table></div></section>
  <section><h2>Hardverski brojači</h2>
    <p class="small muted">uProf; finalna verzija sa 6 niti, stare verzije na jednoj niti (sesije <code>2026-11-15_ver_*</code>, profilna gradnja). Ciklusi i instrukcije su zbir svih niti, procijenjeni iz uzoraka (uzorci × razmak ÷ broj
    koraka u nominalnom trajanju uzorkovanja). Broj koraka je iz vremena pod profilerom.</p>
    <div class="scroll"><table id="lvCounters"></table></div></section>
  <section><h2>Kvalitet rješenja pritiska</h2><p class="small muted">Medijan kroz 100 koraka (<code>smoke_bench --quality</code>).</p>
    <div class="scroll"><table id="lvQuality"></table></div></section>
</div>
"""

JS = r"""
// ---------- the final version: marked by its text colour, SIMD / OMP tab, three levels (tools/uprof_report_extra.py) ----------
const FINAL_W = (g) => WL.find((w) => w.final && w.grid === g);
const finalGrids = () => WL.filter((w) => w.final).map((w) => w.grid).sort((a, b) => a - b);
let simdGridChoice = 64;
function paintFinal() {
  document.querySelectorAll("#wsel option").forEach((o) => o.classList.toggle("final", !!WL[+o.value].final));
  el("wsel").classList.toggle("final", !!W().final);
  ["cmpA", "cmpB"].forEach((id) => { el(id).querySelectorAll("option").forEach((o) => o.classList.toggle("final", o.value === DATA.finalVersion));
    el(id).classList.toggle("final", el(id).value === DATA.finalVersion); });
  el("grVer").querySelectorAll("button").forEach((b) => b.classList.toggle("final", b.dataset.v === DATA.finalVersion));
  if (W().version === DATA.finalVersion) el("grGrid").querySelectorAll("button").forEach((b) => b.classList.add("final"));
  const names = {};
  WL.filter((w) => w.final).forEach((w) => Object.values(w.s).forEach((i) => { names[S[i].id] = 1; }));
  el("allTable").querySelectorAll("tr").forEach((tr) => { const td = tr.querySelector("td"); if (td) tr.classList.toggle("final", !!names[td.textContent]); });
  el("allStacks").querySelectorAll("tr").forEach((tr) => { const td = tr.querySelector("td"); if (td) tr.classList.toggle("final", !!names[td.title]); });
  // A warning in the header, visible on every tab. (The name of the final version is already in the list there.)
  let badge = "";
  if (/d19cmp/.test(W().run)) badge = ` <span class="verdict bad">Imena funkcija i faze ove sesije nisu pouzdani</span>`;
  el("kinds").innerHTML += badge;
  if (/d19cmp/.test(W().run)) el("kinds").title = "Program te sesije je ponovo izgrađen prije nego što su imena pročitana, pa adrese ne odgovaraju. Zbirni brojevi cijele sesije (CPI, keš, ms) ne zavise od imena.";
  else el("kinds").title = "";
}
function renderSimd() {
  const status = {used: "koristi finalna verzija", other: "samo druga verzija", no: "nema efekta / ne koristi se"};
  const cards = (group) => DATA.examples.filter((x) => x.group === group).map((x) =>
    `<div class="card"><span class="tag st ${x.status}">${status[x.status]}</span><h3>${esc(x.title)}</h3>`
    + `<p class="q"><code>${esc(x.where)}</code></p><pre>${esc(x.code)}</pre><div class="plain">${x.text}</div></div>`).join("");
  el("ompCards").innerHTML = cards("omp");
  el("simdCards").innerHTML = cards("simd");
  if (!FINAL_W(simdGridChoice)) simdGridChoice = finalGrids()[0];
  seg("simdGrid", finalGrids().map((g) => [g, g + "³ Finalna optimizirana verzija"]), simdGridChoice, (v) => { simdGridChoice = +v; render(); });
  el("simdGrid").querySelectorAll("button").forEach((b) => b.classList.add("final"));
  const w = FINAL_W(simdGridChoice), s = w && (ses(w, "time") || ses(w, "pmc"));
  if (!s) return;
  let rows = `<tr><th>Funkcija</th><th>Faza</th><th class="num">udio %</th>${WIDTH_SHORT.map((x) => `<th class="num wrap">${x}</th>`).join("")}<th style="width:22%"></th></tr>`;
  for (const f of s.functions.filter((f) => f.share >= 1)) {
    const sum = (f.vw || []).reduce((a, b) => a + b, 0), p = sum ? f.vw.map((v) => 100 * v / sum) : [];
    rows += `<tr><td>${esc(f.name)}</td><td>${tag(f.phase)}</td><td class="num">${fmt(f.share, 1)}</td>`
      + [0, 1, 2, 3].map((i) => `<td class="num">${fmt(p[i], 1)}</td>`).join("")
      + `<td><div class="stack thin">${p.map((v, i) => `<div style="width:${v}%;background:${WIDTH_COLORS[i]}"></div>`).join("")}</div></td></tr>`;
  }
  el("simdTable").innerHTML = rows;
  el("simdLegend").innerHTML = WIDTH_SHORT.map((x, i) => `<span><span class="dot" style="background:${WIDTH_COLORS[i]}"></span>${x}</span>`).join("");
}
function renderLevels() {
  const L = DATA.levels;
  if (!L) { el("lvNote").textContent = "Mjerenja nivoa nisu učitana."; return; }
  const grids = [64, 96, 128].filter((g) => L.grids[g]), V = (g, label) => (L.grids[g] || {})[label], T = (g, label) => (V(g, label) || {}).total;
  const OLD = [["m3", "Naivna (M3, bez vektorizacije)"], ["m3auto", "M3 + auto-vektorizacija"]];
  const oldGrids = [64, 128].filter((g) => L.grids[g] && OLD.some(([v]) => V(g, v)));
  const title = (g) => `<span class="final">${g}³ Finalna optimizirana verzija</span>`;
  const oldTitle = (g, v) => `${g}³ ${OLD.find((o) => o[0] === v)[1]}`;
  const row = (cells, head) => `<tr>${cells.map((c, i) => head ? `<th class="${i ? "num wrap" : ""}">${c}</th>` : `<td class="${i ? "num" : ""}">${c}</td>`).join("")}</tr>`;
  const std = grids.filter((g) => T(g, "std6") && T(g, "t6"));
  el("lvNote").innerHTML = `Protokol D10: Release, ${L.rounds.t6} naizmjeničnih rundi po 100 koraka poslije 10 koraka zagrijavanja, bez profilera. Prikazan je `
    + `<b>medijan medijana rundi</b>; nijedna runda nije izbačena. Sirovi podaci: <code>perf/rounds/${esc(L.folder)}/</code>. Apsolutna vremena važe samo za ovaj računar (PC-2, Ryzen 5 5500).`
    + (std.length ? ` OpenMP (D26) prema prethodnoj finalnoj verziji sa <code>std::thread</code>, ista sesija: ` + std.map((g) => `${g}³ S = ${fmt(T(g, "std6").ms / T(g, "t6").ms, 2)}`).join(", ") + " (PERF_LOG.md, P-007)." : "");
  const card = (head, t, c, extra) => `<div class="card"><h3>${head}</h3><p class="q">${c.toLocaleString("de-DE")} ćelija</p>`
    + `<div class="big">${fmt(t.ms, 2)} <span class="unit">ms po koraku</span></div><div class="big">${fmt(1000 / t.ms, t.ms > 100 ? 1 : 0)} <span class="unit">koraka u sekundi</span></div>`
    + `<div class="plain">Obrađeno: <b>${fmt(c / t.ms / 1000, 1)}</b> miliona ćelija/s (${fmt(t.ms * 1e6 / c, 2)} ns po ćeliji)<br>`
    + `Medijani rundi: ${fmt(t.lo, 2)} do ${fmt(t.hi, 2)} ms<br>Najbrži / najsporiji korak: ${fmt(t.min, 2)} / ${fmt(t.max, 2)} ms<br>`
    + `Budžet frejma na 60 FPS (16.67 ms): solver troši ${fmt(100 * t.ms / (1000 / 60), 0)} %${t.ms > 1000 / 60 ? ", <b>ne staje u 60 FPS</b>" : ", staje"} (bez crtanja)${extra || ""}</div></div>`;
  el("lvCards").innerHTML = grids.map((g) => card(title(g), T(g, "t6"), g ** 3)).join("");
  el("lvOldCards").innerHTML = oldGrids.map((g) => OLD.filter(([v]) => V(g, v)).map(([v]) => { const t = T(g, v), f = T(g, "t6");
    return card(oldTitle(g, v), t, g ** 3, `<br><span class="final">Finalna je ${fmt(t.ms / f.ms, 1)}x brža</span> (Δ ${fmt(100 * (1 - f.ms / t.ms), 1)} % vremena koraka)`); }).join("")).join("");
  const stages = ["sources", "forces", "advect_velocity", "projection", "advect_scalars", "total"];
  const stageName = Object.assign({}, OFFICIAL_STAGE, {total: "cijeli korak"});
  el("lvOld").innerHTML = row(["Faza"].concat(oldGrids.flatMap((g) => OLD.filter(([v]) => V(g, v)).map(([v]) => `${g}³ S finalne prema: ${OLD.find((o) => o[0] === v)[1]}`))), true)
    + stages.map((st) => row([stageName[st] || st].concat(oldGrids.flatMap((g) => OLD.filter(([v]) => V(g, v)).map(([v]) => {
      const a = V(g, v)[st], b = V(g, "t6")[st]; return a && b ? `${fmt(a.ms / b.ms, 2)}x` : "nije izmjereno"; }))))
      .replace("<tr>", st === "total" ? '<tr class="final">' : "<tr>")).join("");
  const cols = [];
  for (const g of grids) {
    if (oldGrids.includes(g)) OLD.filter(([v]) => V(g, v)).forEach(([v]) => cols.push([g, v, oldTitle(g, v)]));
    cols.push([g, "t6", title(g)]);
  }
  el("lvStages").innerHTML = row(["Faza"].concat(cols.map((c) => c[2])), true)
    + stages.filter((st) => V(grids[0], "t6")[st]).map((st) => row([stageName[st] || st].concat(cols.map(([g, v]) => { const x = (V(g, v) || {})[st];
      return x ? `${fmt(x.ms, 3)} (${fmt(100 * x.ms / T(g, v).ms, 0)} %)` : "nije izmjereno"; })))).join("");
  const counts = Object.keys(L.rounds).filter((l) => /^t\d+$/.test(l)).map((l) => +l.slice(1)).sort((a, b) => a - b);
  el("lvThreads").innerHTML = row(["Niti"].concat(grids.map((g) => title(g) + " ms / ubrzanje / efikasnost")), true)
    + counts.map((n) => row([n + (n === 6 ? " (finalna)" : "")].concat(grids.map((g) => { const x = T(g, "t" + n).ms, one = T(g, "t1").ms;
      return `${fmt(x, 2)} / ${fmt(one / x, 2)}x / ${fmt(100 * one / x / n, 0)} %`; }))).replace("<tr>", n === 6 ? '<tr class="final">' : "<tr>")).join("");
  el("lvCells").innerHTML = row(["Mreža", "ćelija prema 64³", "vrijeme prema 64³", "ns po ćeliji", "milion ćelija/s"], true)
    + grids.map((g) => { const t = T(g, "t6").ms, c = g ** 3; return row([title(g), fmt(c / 64 ** 3, 2) + "x", fmt(t / T(64, "t6").ms, 2) + "x", fmt(t * 1e6 / c, 2), fmt(c / t / 1000, 1)]); }).join("");
  const counterRow = (head, w, g) => { const sp = w && ses(w, "pmc"); if (!sp) return row([head, "nije izmjereno"]);
    const a = (n) => agg(sp, sp.functions, n), info = (DATA.infos.find((i) => i.group === sp.group) || {}).text || "";
    const sec = +((info.match(/seconds_per_workload:\s*(\d+)/) || [])[1]), steps = sec * 1000 / msOf(sp);
    const ev = sp.events.find((e) => /CYCLES_NOT_IN_HALT/.test(e.name)), ei = sp.events.find((e) => /^RETIRED_INST(?!_)|RETIRED_INST \(/.test(e.name));
    const cyc = ev && a("CYCLES_NOT_IN_HALT") * (+ev.interval) / steps, ins = ei && a("RETIRED_INST") * (+ei.interval) / steps;
    return row([head, fmt(a("CPI"), 2), fmt(ins / 1e6, 1), fmt(cyc / 1e6, 1), fmt(cyc / g ** 3, 1), fmt(100 - a("%L1_DC_MISSES"), 1), fmt(a(L2), 2), fmt(a(L3), 2), fmt(a(RAM), 2), fmt(a("%RETIRED_BR_INST_MISP"), 2)]); };
  el("lvCounters").innerHTML = row(["Mreža / verzija", "CPI", "instrukcija/korak (mil.)", "ciklusa/korak (mil.)", "ciklusa/ćelija", "L1 pogodaka %", "iz L2 /1000", "iz L3 /1000", "iz RAM-a /1000", "pogrešnih grananja %"], true)
    + grids.flatMap((g) => (oldGrids.includes(g) ? OLD.map(([v]) => counterRow(oldTitle(g, v), findV(v, g), g)) : [])
      .concat([counterRow(title(g), FINAL_W(g), g)])).join("");
  el("lvQuality").innerHTML = row(["Mreža", "rms divergencija poslije projekcije", "reziduum Poissonove jednačine (max)"], true)
    + grids.map((g) => L.quality[g] ? row([title(g), fmt(L.quality[g].rms, 5), fmt(L.quality[g].residual, 5)]) : "").join("");
}
"""


def extend_page(page):
    def put(old, new):
        nonlocal page
        assert page.count(old) == 1, (page.count(old), old)
        page = page.replace(old, new)
    put("ul { margin:6px 0; padding-left:22px; }\n", "ul { margin:6px 0; padding-left:22px; }\n" + CSS)
    put('<div class="tab" id="t-summary">', HTML + '\n<div class="tab" id="t-summary">')
    put('["cmp","Poređenje verzija"],', '["levels","Testovi kroz sva tri nivoa"],["simd","Korištenje SIMD i OMP"],["cmp","Poređenje verzija"],')
    put("// ---------- shell ----------", JS + "\n// ---------- shell ----------")
    put("const RENDER = {grade: renderGrade,", "const RENDER = {levels: renderLevels, simd: renderSimd, grade: renderGrade,")
    put("  RENDER[state.tab]();\n", "  RENDER[state.tab]();\n  paintFinal();\n")
    return page
