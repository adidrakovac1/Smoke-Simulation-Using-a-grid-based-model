# docs/plan: pregled dokumenata

| Dokument | Za šta služi |
| :--- | :--- |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Podjela na Solver / Renderer / Integration, struktura foldera, podaci, interfejs, pravila |
| [PLAN.md](PLAN.md) | Milestone-ovi serijske faze, podjela posla, otvorene odluke, rizici |
| [TODO/M4_HANDOFF.md](TODO/M4_HANDOFF.md) | Predaja statusa M4: urađeno, odbačeno i preostali koraci |
| [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md) | Tačan plan pisanja za M0 do M2: fajlovi, potpisi, redoslijed, testovi, nalazi iz radova |
| [MATH.md](MATH.md) | Matematika jednog koraka simulacije, s referencama na literaturu |
| [VERIFICATION.md](VERIFICATION.md) | Testovi tačnosti, referentni rezultat, protokol mjerenja |
| [CLI_OUTPUT.md](CLI_OUTPUT.md) | Šta ispisuje konzolni program `smoke_cli` (raspored ispisa, parametri) |
| [OPTIMIZATION.md](OPTIMIZATION.md) | Ljestvica optimizacija (nivo 1 iz laba, nivo 2 napredno), protokol poređenja, normalizacija po računaru (S, Δ, E) |
| [PERF_LOG.md](PERF_LOG.md) | Evidencija: otisci računara, šablon unosa, šema `perf/results.csv` |
| [EXECUTION_PLAN.md](EXECUTION_PLAN.md) | Radni plan od 2026-11-11: M4d (profiling), M-VIZ (vizualizacija), M-OBS (prepreke); tačke zaustavljanja G0 do G3 |
| [PROFILE.md](PROFILE.md) | Tabela hardvera (PC-2), propusnost memorije i E, profil iz AMD uProf-a i hipoteze H1 do H5 |
| [OBSTACLES.md](OBSTACLES.md) | Prepreke u kutiji: voxelizacija mesha, rijetke liste, fizika na površini, testovi, trošak |
| [REPORT_DRAFT.md](REPORT_DRAFT.md) | Nacrt izvještaja o serijskoj fazi: algoritam, tačnost, tabela S/Δ/E, profil, prepreke |
| [TODO/MOBS_HANDOFF.md](TODO/MOBS_HANDOFF.md) | Privremeno: gdje je rad stao i šta je sljedeće |
| [img/](img/) | Slike iz provjere bez ruku (M-VIZ, M-OBS) |
| `../PREZENTACIJA.md` | Materijal za prezentaciju: dim u kući, ventilatori, prozori, pokretne prepreke |
| `../../perf/` | Mjerenja (`results.csv`), runde i uProf izvještaji (`perf/uprof/report_v2.html`) |
| [CLAUDE_PROMPT.md](CLAUDE_PROMPT.md) | Promptovi za Claude CLI |
| `../reference/PRS_Vektorizacija/` | Laboratorijski primjer vektorizacije (izvor tehnika nivoa 1) |
| `../CPU_literatura/` | Radovi za CPU dio (PDF) |
| [`../GPU_literatura/`](../GPU_literatura/README.md) | Radovi za GPU dio (PDF), s pregledom šta koji daje |
| `../Windows_Setup_Uputstvo.pdf` | Instalacija alata i pokretanje renderera na Windowsu |
| `../../README.md` | Gradnja i pokretanje na Windowsu, macOS-u i Linuxu |
| `../../CLAUDE.md` | Pravila koja Claude CLI čita automatski |

Redoslijed čitanja za novog člana: glavni `README.md` (gradnja i pokretanje; na Windowsu i PDF uputstvo), pa
ARCHITECTURE, PLAN, MATH, VERIFICATION. Tabela odluka D1 do D26 je u PLAN.md; detalji su u dokumentima na koje se
odluke odnose (ARCHITECTURE, PERF_LOG, OBSTACLES...).
