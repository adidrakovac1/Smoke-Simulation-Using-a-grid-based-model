# GPU literatura

Radovi za GPU dio projekta ([`GPU/README.md`](../../GPU/README.md)). CPU literatura je u
[`../CPU_literatura/`](../CPU_literatura/). Kolona "API" kaže čime je rad **stvarno** pisan: mi koristimo samo
OpenGL (D29), pa se iz CUDA i Direct3D radova uzima metoda, ne kod.

## Radovi u ovom folderu

| Oznaka | Rad | API | Šta nam daje | Korak |
| :--- | :--- | :--- | :--- | :--- |
| **[Yildirim05]** | G. Yıldırım, *Smoke Simulation on Programmable Graphics Hardware*, magistarski rad, METU, 2005 (`Yildirim2005_...pdf`) | OpenGL + Cg | **Najbliže našem projektu:** 3D dim, semi-Lagrangeova advekcija, uzgon, vorticity confinement i Jacobi, urađeno i na CPU-u i na GPU-u. Polja su "flat 3D" teksture (slojevi poredani u jednoj 2D teksturi) | G2, G3 |
| **[Crane07]** | K. Crane, I. Llamas, S. Tariq, *Real-Time Simulation and Rendering of 3D Fluids*, GPU Gems 3, pogl. 30 (`Crane2007_...pdf`) | Direct3D 10 | 3D teksture i crtanje sloj po sloj preko geometry shadera (ista ideja kao naš put `fragment`, `layers.geom`), pokretne prepreke, MacCormack, ray marching | G2, G4, G5 |
| **[Harris03]** | M. Harris i dr., *Simulation of Cloud Dynamics on Graphics Hardware*, Graphics Hardware 2003 (`Harris2003_...pdf`) | Cg; OpenGL se spominje samo uz color mask | 3D simulacija oblaka; poređenje Jacobi i red-black na GPU-u; pakovanje četiri pritiska u jedan RGBA texel | G2, G5 |
| **[Goodnight03]** | N. Goodnight i dr., *A Multigrid Solver for Boundary Value Problems Using Programmable Graphics Hardware*, 2003 (`Goodnight2003_...pdf`) | OpenGL | Multigrid u fragment shaderima, s mjerenjem uskih grla | G5 |
| **[Glimberg09]** | S. Glimberg, K. Erleben, J. Bennetsen, *Smoke Simulation for Fire Engineering using a Multigrid Method on Graphics Hardware*, VRIPHYS 2009 (`Glimberg2009_...pdf`) | CUDA | Dim na kolociranoj mreži (kao naša), Jacobi naspram multigrida, prepreke na grubim nivoima | G5 |
| **[Krukov24]** | I. Krukov, *Rendering Water Using Compute Shaders and Navier Stokes Equations*, Colorado School of Mines (`Krukov2024_...pdf`; godina prema adresi fajla) | OpenGL 4.3 compute | Advekcija i Jacobi u compute shaderu, veličina radnih grupa. Voda, 2D, studentski rad | G2 |
| **[Gridfluid08]** | *Gridfluid: 3D Grid Based Fluid Simulator*, BME, 2008 (već je bio u `docs/`) | OpenGL + Cg | 3D mreža, flat 3D teksture, Jacobi, early-z preskakanje, više GPU-ova | G2, G5 |
| **[VortexParticle11]** | *An efficient adaptive vortex particle method for real-time smoke*, 2011 (već je bio u `docs/`) | CUDA | Detalji turbulencije preko vrtložnih čestica; druga metoda od naše | ideja |

Preporučeni redoslijed čitanja: [Yildirim05], [Crane07], [Harris04], zatim [Krukov24] za compute put. Multigrid
radovi tek za G5, jer mijenjaju rezultat i traže odluku tima.

## Na internetu (nije PDF u ovom folderu)

- **[Harris04]** M. Harris, *Fast Fluid Dynamics Simulation on the GPU*, GPU Gems, pogl. 38: osnovni rad, 2D, Cg.
  <https://developer.nvidia.com/gpugems/gpugems/part-vi-beyond-triangles/chapter-38-fast-fluid-dynamics-simulation-gpu>
- Y. Liu, X. Liu, E. Wu, *Real-Time 3D Fluid Simulation on GPU with Complex Obstacles*, Pacific Graphics 2004,
  DOI 10.1109/PCCGA.2004.1348355: prepreke proizvoljnog oblika. PDF nismo uspjeli preuzeti; pročitan je samo sažetak.

Kod kao uzor (ne kopirati bez provjere licence; kod nije pokretan):

- <https://github.com/prideout/fluidsim>: 3D fluid u OpenGL-u, layered FBO i 3D tekstura, kao naš put `fragment`. CC BY 3.0.
- <https://github.com/ernerdgn/3d-fluid-smoke-sim>: 3D dim, OpenGL 4.3; iste faze i kao `.comp` i kao `.frag`. Licenca nije navedena.
- <https://github.com/Bixio999/3d-fluid-simulation>: 3D fluid i dim s dinamičkim preprekama u OpenGL-u, po [Crane07]. MIT.

## Izvori preuzetih PDF-ova (2026-12-23)

- [Yildirim05]: <https://etd.lib.metu.edu.tr/upload/12606545/index.pdf> (preuzeto preko web.archive.org)
- [Crane07]: <https://www.cs.cmu.edu/~kmcrane/Projects/GPUFluid/paper.pdf>
- [Harris03]: <https://users.cg.tuwien.ac.at/bruckner/ss2004/seminar/A3b/Harris2003%20-%20Simulation%20of%20Cloud%20Dynamics%20on%20Graphics%20Hardware.pdf>
- [Goodnight03]: <https://www.cs.jhu.edu/~misha/ReadingSeminar/Papers/Goodnight03.pdf>
- [Glimberg09]: <https://diglib.eg.org/server/api/core/bitstreams/9c5b56cd-307b-4384-83c3-d8a33f0de47d/content>
- [Krukov24]: <https://people.mines.edu/jpaone/wp-content/uploads/sites/267/2024/11/renderingWater.pdf>
