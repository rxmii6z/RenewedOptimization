# Technical details

[Back to the README](../README.md)

## Settings

Each part can be turned off in [RenewedOptimisation.ini](../RenewedOptimisation.ini): `1` = on (default), `0` = off.

| Setting | What it does |
|---|---|
| `SkipSameShaderValues` | does not send to Direct3D the values that it already has |
| `SkipFarGangAreas` | does not draw the gang areas that are far outside the radar |
| `FastCarShadows` | same detailed shadows of vehicles, made with less work |
| `FewerFileReads` | the game and SanViveLuaHud no longer look at the same files on every frame |
| `IndexModels` | finds the models of a new area at once: fewer short freezes on large maps |
| `SplitTextureFiles` | makes the textures of very large files over several frames: no more long freeze when they arrive |
| `FastNameKeys` | the keys that the game makes from the names of models and animations, made faster |

## How it works

Everything was found by measuring the game first, with and without mods.

- **Shader values.** The render pipelines send all the values of their shaders again for each object. In Project Eagle that is
  about 25,000 calls per frame, and more than 90% change nothing. The mod keeps a copy of what the device holds and drops the
  calls that change nothing. The copy is forgotten after a device reset, and whenever a state block is used.
- **Gang areas.** The game draws every gang area of the map on the radar, even those on the other side of it. Areas further
  than three times the range of the radar are skipped. The map of the pause menu is not touched.
- **Shadows of vehicles.** The outline of a detailed shadow is a list of edges, and the game searches that list from the start
  for each edge. The mod compares 8 edges at a time (SSE2) and gives the same list in the same order. The triangles are also copied faster.
- **Files.** Without a frame limiter, the game opens the file of the current music track at every turn of its main loop.
  SanViveLuaHud reads the date of `hud.lua` on every frame. The answers are now kept for a fraction of a second.
- **Models.** When the collisions of an area are loaded, the game reads its whole list of models once for each name. The mod
  uses a sorted index. If a name is not in it, the game's own search still runs.
- **Large texture files.** The game makes all the textures of a file in one frame. In big mod packs a single file can hold
  hundreds of them (38 MB in our test: a freeze of 39 ms). The mod makes them for about 1 ms at a time while the game believes
  that the file is still being read. When something needs the file at once, it is finished at once, as before.
- **Names.** The game looks for models and animations by a key made from their name. The mod makes the same key without a slow
  function of the C library.

**About multithreading**: the mod itself stays on the main thread of the game. Scripts, physics and AI expect to run one after
the other, so moving them would break things. Drawing is the part that can move to other cores, and DXVK already does it well.

## Build

Visual Studio with C++, and CMake 3.20 or newer:

```
cmake -S . -B build -A Win32
cmake --build build --config Release
```

The mod is `build/Release/RenewedOptimisation.asi`.
