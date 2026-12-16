# Metal verzija za macOS: PROVJERITI

Ovdje nema koda. Folder čuva mjesto za moguću GPU verziju za Mac.

**Zašto:** GPU verzija koristi OpenGL 4.3 compute shadere (D28). macOS ima OpenGL samo do 4.1, pa OpenGL GPU
verzija na Macu ne radi (`smoke_gpu_check` vraća kod 2, provjereno na PC-1, Apple M4, 2026-12-16). Na Macu
compute posao radi **Metal**.

**Šta treba provjeriti prije koda:**

1. Da li tim želi Mac verziju ili se GPU mjeri samo na računarima s OpenGL 4.3.
2. Koliko posla traži: Metal shaderi (MSL) su drugi jezik, pa bi se svaka faza iz `GPU/shaders/*.comp`
   pisala dvaput. Moguća pomoć: isti C++ interfejs (`GpuSolver`) s dvije implementacije.
3. Gradnja: Metal treba Objective-C++ (`.mm`) ili `metal-cpp` (nova zavisnost, traži odobrenje tima).
4. Mjerenje: kako bi se brojevi s Apple GPU-a poredili s OpenGL brojevima s drugog računara. Zaključci se
   pišu kao S i Δ uz otisak računara (OPTIMIZATION.md).
5. Vizualizacija: Renderer je OpenGL 4.1 na Macu, pa bi gustina išla Metal → CPU → OpenGL tekstura.
