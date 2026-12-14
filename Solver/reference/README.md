# reference

Ovdje se čuvaju **referentni rezultati serijske verzije**: gustina poslije 100 koraka na mreži 64³ (sirovi
`float32`) i sažetak `.bin.txt` (kompajler, commit, parametri, FNV-1a hash, min, max, srednja vrijednost).
Sve kasnije verzije (vektorizovane, s nitima) se porede s njima. Postupak: `../../docs/plan/VERIFICATION.md`,
odjeljak 3.

| Fajl | Računar | Kompajler | Commit |
| :--- | :--- | :--- | :--- |
| `serial_64_100steps_pc2.bin` | PC-2 (Windows, x86-64) | GNU 16.2.0 (MSYS2 UCRT64) | `73ceb9e` (M3) |
| `serial_64_100steps_pc1.bin` | PC-1 (Apple M4, macOS) | AppleClang 21 | `58d0e18` |

Referenca zavisi od računara i kompajlera, pa se poredi s referencom **istog** računara:

```
Solver/build/smoke_bench --verify Solver/reference/serial_64_100steps_pc2.bin
```

Nova referenca se snima sa `smoke_bench --reference Solver/reference/serial_64_100steps_<racunar>.bin`, i to samo
iz provjerene serijske verzije. Test `smoke_tests` (D23) poredi zadani solver s PC-2 referencom; na drugom
računaru i kompajleru razlika može preći prag testa (vidi glavni `README.md`, odjeljak macOS).
