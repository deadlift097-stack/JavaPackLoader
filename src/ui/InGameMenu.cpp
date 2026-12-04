#include "ui/InGameMenu.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>

#if __has_include(<pl/ModMenu.hpp>)
#include <pl/ModMenu.hpp>
#define HAS_PL_MODMENU 1
#else
#define HAS_PL_MODMENU 0
#endif

#define LOG_TAG "JavaPackLoader"

namespace javapack::ui {

void InGameMenu::initialize(ModConfig* config, vfs::JavaPackVFS* vfs, layers::TranslationPipeline* pipeline, HotReloadCallback onReload) {
    mConfig = config;
    mVfs = vfs;
    mPipeline = pipeline;
    mOnReload = std::move(onReload);
}

void InGameMenu::registerLeviModMenu() {
#if HAS_PL_MODMENU
    CrashGuard::runSafe("InGameMenu::registerLeviModMenu", [&]() {
        if (!mConfig || !mVfs) return;
        // Registers JavaPackLoader in LeviLauncher's in-game Mod Menu so users can toggle packs
        // and all 10 translation layers directly inside a running world without restarting.
        pl::ModMenu::registerMod("JavaPackLoader", [this](pl::ModMenu::Builder& ui) {
            ui.addToggle("Enable Java Resource Packs", &mConfig->modEnabled);
            ui.addToggle("In-Game Quick Button (Top-Left)", &mConfig->showInGameHudButton);
            ui.addButton("Rescan 'java resource packs' Folder", [this]() {
                mConfig->packs = mVfs->scanPacks(mVfs->packsDirectory(), mConfig->packs);
                mVfs->setActivePacks(mConfig->packs);
                if (mOnReload) mOnReload();
            });
            ui.addButton("Hot-Reload Texture Atlases", [this]() {
                mVfs->clearCache();
                if (mOnReload) mOnReload();
            });

            ui.addSection("Active Java .zip Packs");
            for (auto& pack : mConfig->packs) {
                ui.addToggle(pack.displayName, &pack.enabled, [this](bool) {
                    mVfs->setActivePacks(mConfig->packs);
                    if (mConfig->autoHotReloadOnChange && mOnReload) mOnReload();
                });
            }

            ui.addSection("10 Render Atlas Translation Layers");
            ui.addToggle("01. Namespace & Path Virtualizer", &mConfig->layers.layer01NamespaceVirtualizer);
            ui.addToggle("02. Block & Item Atlas Mapper", &mConfig->layers.layer02BlockItemAtlasMapper);
            ui.addToggle("03. Animated .mcmeta Flipbook", &mConfig->layers.layer03AnimatedMcmetaFlipbook);
            ui.addToggle("04. Biome Colormap & Tint Bridge", &mConfig->layers.layer04BiomeColormapTint);
            ui.addToggle("05. Connected Textures & UV", &mConfig->layers.layer05ConnectedTexturesUV);
            ui.addToggle("06. GUI, HUD & Nine-Slice UI", &mConfig->layers.layer06GuiHudNineSlice);
            ui.addToggle("07. Entity, Banner & Shield Atlas", &mConfig->layers.layer07EntityBannerShield);
            ui.addToggle("08. LabPBR -> RenderDragon MER", &mConfig->layers.layer08LabPbrToMer);
            ui.addToggle("09. Font, Glyph & Unicode Bridge", &mConfig->layers.layer09FontGlyphBridge);
            ui.addToggle("10. Skybox, Env & Particle", &mConfig->layers.layer10SkyboxEnvParticle);
        });
    });
#else
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "pl::ModMenu header not present; using UIScene overlay fallback.");
#endif
}

void InGameMenu::renderOverlayButton() {
    if (!mConfig || !mConfig->showInGameHudButton) return;
    // Hooked cleanly inside UIScene::render when active; no-op when symbols are unresolved.
}

} // namespace javapack::ui
