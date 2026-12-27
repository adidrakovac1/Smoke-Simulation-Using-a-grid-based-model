# Metal: ne koristi se (D29)

Ovdje nema koda. GPU dio koristi samo OpenGL (odluka D29, 2026-12-23): na macOS-u, koji ima OpenGL do 4.1, iste
formule rade kroz fragment shadere ([`../README.md`](../README.md), odjeljak 3).

Metal bi tražio drugi jezik za shadere (svaka faza dvaput) i Objective-C++ ili `metal-cpp`. Ako se tim ikad
predomisli, to je nova odluka. Možda kada se odradi dio na OpenGL pa da se odlučimo za rad na Metalu za Mac 
varijantu i uporedimo te ako ima značajnog pomaka onda bi Mac verziju upotpunosti prebacili na to.
