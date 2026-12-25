# Technical details

[Back to the README](../README.md)

## Settings

Each part can be turned off in [RenewedOptimization.ini](../RenewedOptimization.ini): `1` = on (default), `0` = off.

| Setting | What it does |
|---|---|
| `SkipSameShaderValues` | does not send to Direct3D the values that it already has |
| `SkipFarGangAreas` | does not draw the gang areas that are far outside the radar |
| `FastCarShadows` | same detailed shadows of vehicles, made with less work |
| `FewerFileReads` | the game and SanViveLuaHud no longer look at the same files on every frame |
| `IndexModels` | finds the models of a new area at once: fewer short freezes on large maps |
| `SplitTextureFiles` | makes the textures of large files over several frames: no more long freeze when they arrive |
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
  uses a sorted index. The same index answers when a model is looked for by its name, which some mod packs do for many
  names when the player enters another region. If a name is not in it, the game's own search still runs.
- **Large texture files.** The game makes all the textures that arrive together in one frame. In big mod packs that can be
  tens of megabytes. From 1.5 MB, the mod makes them for about 1 ms at a time while the game believes that they are still
  being read. A vehicle, a character or a weapon that is needed at once is never delayed. If the game must wait for something
  else, unfinished scenery is put back in the queue instead of being finished in one long frame.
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

The mod is `build/Release/RenewedOptimization.asi`.
