# GPU implementacija (idući dio projekta)

Ovaj folder je rezervisan za **GPU implementaciju** iste simulacije dima. Kod još nije napisan (odluka D27,
[`docs/plan/PLAN.md`](../docs/plan/PLAN.md)).

## Veza s CPU dijelom

CPU implementacija je gotova i nalazi se u [`Solver/`](../Solver/README.md): serijska referenca, vektorizacija
(M4) i OpenMP niti (D19, D26). Za GPU dio ona ostaje **referenca**:

- ista fizika i isti redoslijed faza koraka ([`docs/plan/MATH.md`](../docs/plan/MATH.md));
- GPU rezultat se poredi s CPU rezultatom ([`docs/plan/VERIFICATION.md`](../docs/plan/VERIFICATION.md),
  `smoke_bench --verify`). Bit po bit ista vrijednost na GPU-u vjerovatno neće biti moguća, pa dozvoljeno
  odstupanje određuje tim (VERIFICATION.md, odjeljak 5: za GPU se već očekuje veća tolerancija);
- ubrzanje se mjeri prema CPU verziji, po pravilima iz [`docs/plan/OPTIMIZATION.md`](../docs/plan/OPTIMIZATION.md)
  i uz unos u [`docs/plan/PERF_LOG.md`](../docs/plan/PERF_LOG.md).

## Otvorena pitanja (odlučuje tim prije prvog koda)

1. **Tehnologija.** CUDA radi samo na NVIDIA karticama (ne na Macu). OpenGL compute shaderi bi pasali uz
   Renderer, ali traže OpenGL 4.3, a macOS ima samo 4.1. Metal radi samo na Macu. Vulkan/WebGPU rade svuda,
   ali su nova zavisnost.
2. **Na kojim računarima se mjeri** (otisak računara kao kod CPU mjerenja).
3. **Tolerancija** pri poređenju s CPU referencom.
4. **Veza s vizualizacijom:** da li `Integration/` bira CPU ili GPU solver, i da li gustina ostaje na GPU-u
   bez kopiranja nazad.
