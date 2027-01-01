# The engine of Sacra Ancaria

This is a **modified version of [SacredBild](https://github.com/kirides/sacred-bild) 0.12.3 by kirides**, changed by Bardur in
December 2026 (state of 2027-01-01, revision `56cbc08f1a0b`) and distributed under the same license, GPL-3.0 (see `LICENSE`).
The changes are Copyright (C) 2026 Bardur; SacredBild itself is by kirides.
It is not made or supported by kirides: please report problems with Sacra Ancaria to Sacra Ancaria.

What was added: the light (`src/bild/ddrawrhi/luce.cpp` and `shaders/luce.hlsl`), the packs with the new pictures and reliefs
(`ddrawrhi/anc.h`), the new menu, windows, loading screens, options and films (`src/bild/ui`), snow, fog and rain, the sound of places
(`src/bild/sound`), what the Sacra Ancaria way of playing adds to the game (`src/bild/game`: invasions, the arena, fishing, the book of
beasts, the arts and the rest), and `tools/esplora`, which draws the world from the map files without the game. `README.md` and `docs/` are SacredBild's own.

## Building it

Windows, Visual Studio 2022 Build Tools with C++, CMake and vcpkg, and Python 3:

```
py costruisci.py
```

The result is `out/build/ancaria/RelWithDebInfo/ddraw.dll` (32 bit). The first build downloads the libraries through vcpkg.
