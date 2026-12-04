# JavaPackLoader (LeviPack)

Load **Minecraft: Java Edition `.zip` resource packs** directly on **Minecraft Bedrock Edition (LeviLauncher, `arm64-v8a`)** without converting `.zip` files to `.mcpack`.

## Features
- **Dedicated `java resource packs` Folder**: Automatically creates `games/com.mojang/java resource packs` on startup. Drop any Java `.zip` resource pack (or unzipped folder) directly inside.
- **Zero `.zip` -> `.mcpack` Conversion**: Streams `assets/minecraft/...` and `pack.mcmeta` directly from `.zip` archives in memory via `JavaPackVFS`.
- **In-Game Customization**: Toggle packs on/off, adjust priority, toggle any of the 10 translation layers, and hot-reload texture atlases in-game via LeviLauncher's Mod Menu.
- **Crash-Safe World Loading**: Validates `libminecraftpe.so` executable bounds (`CrashGuard`), degrades gracefully if a symbol offset differs, and falls back to vanilla Bedrock textures on malformed entries.

## 10 Render Atlas Translation Layers
Built using symbol offsets, vtables, and byte signatures from the **Bedrock Render Atlas**:
1. **Namespace & Path Virtualizer** (`assets/minecraft/textures/...` -> Bedrock `textures/...`)
2. **Block & Item Atlas Mapper** (`block/*`, `item/*` -> `blocks/*`, `items/*` + name remapping)
3. **Animated `.mcmeta` Flipbook Translator** (`.png.mcmeta` -> Bedrock flipbook frames)
4. **Biome Colormap & Tint Bridge** (`grass.png` / `foliage.png` -> `GrassTessellationPolicy` / `FoliageTessellationPolicy`)
5. **Connected Textures & Blockstate UV Adapter** (`optifine/ctm` -> `BlockTessellator`)
6. **GUI, HUD & Nine-Slice UI Scaler** (`gui/widgets.png`, `icons.png` -> `UIScene` / `HudScreenController`)
7. **Entity, Banner & Shield Atlas Remapper** (`BannerRenderer::_setupTextureAtlas`, `ShieldRenderer::_setupTextureAtlas`)
8. **LabPBR -> RenderDragon MER Translator** (`_s.png` / `_n.png` -> `_mer.png`)
9. **Font, Glyph & Unicode Atlas Bridge** (`font/ascii.png` -> `TrueTypeFont` / `SubmitGlyphImagesToGPU_Backend`)
10. **Skybox, Environment & Particle Translator** (`SkyboxConfig`, `Weather`, `ParticleTrackingSystem`)

## Build (`arm64-v8a`)
```bash
xmake f -y -p android -a arm64-v8a -m release --ndk=/path/to/android-ndk-r28c --ndk_sdkver=28 --ndk_stdcxx=c++_shared
xmake -y
```
This outputs `build/android/arm64-v8a/release/JavaPackLoader.levipack`.
