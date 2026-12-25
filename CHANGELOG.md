# Changelog

## 0.1.0

First version.

- **Shader values**: values that Direct3D already has are not sent again (`SkipSameShaderValues`).
- **Gang areas**: the ones far outside the radar are not drawn (`SkipFarGangAreas`).
- **Shadows of vehicles**: same detailed shadows, made faster (`FastCarShadows`).
- **Files**: the game and SanViveLuaHud no longer look at the same files on every frame (`FewerFileReads`).
- **New areas**: models are found with an index, which removes short freezes on large maps (`IndexModels`).
- **Very large texture files**: made over several frames, which removes long freezes in big mod packs (`SplitTextureFiles`).
- **Names**: the keys of models and animations are made faster (`FastNameKeys`).
- Works with DXVK (recommended) and without it. The log says which one is used.
