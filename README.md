# JavaPackLoader (LeviPack)

Load **Minecraft: Java Edition `.zip` resource packs** directly on **Minecraft Bedrock Edition (LeviLauncher, `arm64-v8a`)** without converting `.zip` files to `.mcpack`.

## Features
- **Dedicated `java_resource_packs` Folder**: Uses `/storage/emulated/0/Android/media/org.levimc.launcher/minecraft/_shared/internal/games/com.mojang/java_resource_packs` (creating it automatically on startup if missing, with `games/com.mojang/java_resource_packs` as fallback). Drop any Java `.zip` resource pack (or unzipped folder) directly inside.
- **Zero `.zip` -> `.mcpack` Conversion**: Streams `assets/minecraft/...` and `pack.mcmeta` directly from `.zip` archives in memory via `JavaPackVFS`.
- **In-Game Customization**: Toggle packs on/off, adjust priority, toggle any of the 10 translation layers, and hot-reload texture atlases in-game.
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
cmake -S . -B build-arm64-v8a   -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake"   -DANDROID_ABI=arm64-v8a   -DANDROID_PLATFORM=android-28   -DANDROID_STL=c++_shared   -DCMAKE_BUILD_TYPE=Release
cmake --build build-arm64-v8a -j
python3 scripts/package_levipack.py --library build-arm64-v8a/libJavaPackLoader.so --manifest manifest.json.in --output build-arm64-v8a/JavaPackLoader.levipack
```
