# version.dll

A small DLL that Sacred Gold loads as `version.dll`. It passes every call on to the real `version.dll` of Windows and, in Sacra
Ancaria, does four things without touching the game's own files:

- it lets the game read files from `remaster\` before its own ones: the new model of the wood elf and the packs of the interface;
- it unpacks the compressed texture packs (`TEXZ`) while the game reads them, so they stay small on disk;
- it plays the two ways of the mod: with `modalita=nuova_ancaria` the files in `remaster\nuova_ancaria\` come first, and the saved
  games of that way are kept in its own folder `save` (`modi.c`);
- it carries other people's mods: `mod=NAME|NAME` are the ones switched on in the launcher, each in its folder `remaster\mod\NAME\`,
  and their files open in place of the game's. The texture packs that a player adds (`TEXTURE04.PAK` and so on) come before ours in the
  game's list, whatever number they have on disk, so that nothing in them changes; that a skin of theirs wins over ours is the work of
  the engine (`texture_loader.cpp`).

`remaster\sacred_motore.ini` holds its settings. The other parts (window, frame limit, monitor) come from before the engine did
that work and stay off: `solo_texture=1`. The comments in the code are in Italian. (C) 2026 Bardur, GPL-3.0.

## Building it

With [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (`ucrt-x86_64`, clang 23):

```
i686-w64-mingw32-clang -O2 -Wall -shared -I. -o version.dll motore.c patch.c pacchi.c modi.c finestre.c panoramica.c fps.c monitor.c version.def -Wl,--kill-at -static-libgcc
```
