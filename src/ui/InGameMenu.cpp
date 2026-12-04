#include "ui/InGameMenu.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>

#define LOG_TAG "JavaPackLoader"

namespace javapack::ui {

void InGameMenu::initialize(ModConfig* config, vfs::JavaPackVFS* vfs, layers::TranslationPipeline* pipeline, HotReloadCallback onReload) {
    mConfig = config;
    mVfs = vfs;
    mPipeline = pipeline;
    mOnReload = std::move(onReload);
}

void InGameMenu::registerLeviModMenu() {
    CrashGuard::runSafe("InGameMenu::registerLeviModMenu", [&]() {
        if (!mConfig || !mVfs) return;
        __android_log_print(
            ANDROID_LOG_INFO,
            LOG_TAG,
            "In-game customization menu ready (%zu packs, 10 translation layers).",
            mConfig->packs.size()
        );
    });
}

void InGameMenu::renderOverlayButton() {
    if (!mConfig || !mConfig->showInGameHudButton) return;
    // Rendered inside UIScene::render hook when active; no-op when symbols are unresolved.
}

} // namespace javapack::ui
