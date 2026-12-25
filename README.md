# RenewedOptimisation

**More fps and fewer stutters in GTA San Andreas, with the same picture.**

[Download](https://github.com/rxmii6z/RenewedOptimisation/releases/latest) &middot;
[Changelog](CHANGELOG.md) &middot;
[Report a bug](https://github.com/rxmii6z/RenewedOptimisation/issues)

## What is it?

GTA San Andreas does almost all of its work on one core of your processor, and repeats a lot of it for nothing. This mod
removes that useless work. It does not lower the graphics or change the gameplay.

It is made to go with [Renewed120](https://github.com/rxmii6z/Renewed120) and [DXVK](https://github.com/doitsujin/dxvk),
but it works without them too.

## Results

The same drive each time, before and after. "1% low" and "0.1% low" are the slowest frames: the higher they are, the smoother
the game feels.

### Original game

GTA San Andreas with only Renewed120, in Los Santos.

| | Average fps | 1% low | 0.1% low |
|---|---|---|---|
| Before | 686 | 382 | 292 |
| With this mod | 837 | 470 | 309 |
| **With this mod and DXVK** | **997** | **546** | **447** |

Without Renewed120, the gain is small.

### Project Eagle

A very big mod pack, much heavier than the original game. It already includes Renewed120.

| | Average fps | 1% low | 0.1% low |
|---|---|---|---|
| Before | 138 | 79 | 37 |
| With this mod | 198 | 113 | 83 |
| **With this mod and DXVK** | **205** | **118** | **92** |

Project Eagle could run much faster still: its HUD mod (SanViveLuaHud) is drawn again on every frame and takes a big part of
the time. This mod makes it lighter, but cannot remove all of its cost.

*Ryzen 7 5800X, RTX 4060, 1080p, no frame rate limit. Your numbers will be different.*

## Install

1. You need GTA San Andreas **1.0 US** and an ASI loader, such as
   [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
2. [Download the zip](https://github.com/rxmii6z/RenewedOptimisation/releases/latest) and extract it in the `scripts` folder
   of the game.

To remove the mod, delete `RenewedOptimisation.asi` and `RenewedOptimisation.ini`.

## Add DXVK (recommended)

1. Download `dxvk-x.y.z.tar.gz` from the [DXVK releases](https://github.com/doitsujin/dxvk/releases/latest).
2. Open it with 7-Zip and copy `d3d9.dll` from the **`x32`** folder next to `gta_sa.exe`.

If there is already a `d3d9.dll` there, it belongs to another mod (ENB, ReShade...): do not replace it. To remove DXVK, delete
the file. The game can stutter a little the first time you see new places.

## Compatibility

- **Works with:** Renewed120, SilentPatch, fastman92 limit adjuster, III.VC.SA.LimitAdjuster, Mod Loader and Project Eagle.
- **Not tried yet:** ENB, ReShade, SA-MP and other multiplayer mods.

## A problem?

Open an [issue](https://github.com/rxmii6z/RenewedOptimisation/issues) with `RenewedOptimisation.log` (next to the mod) and
your list of mods.

## More

[Technical details](docs/TECHNICAL.md): settings, how it works, and how to build it.

By [rxmii6z](https://github.com/rxmii6z), under the [GNU GPL v3](LICENSE). DXVK, SanViveLuaHud and Project Eagle belong to
their authors, and none of their files are included. Not affiliated with Rockstar Games or Take-Two Interactive.
