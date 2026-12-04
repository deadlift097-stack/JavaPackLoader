#pragma once

#include "javapack/Config.hpp"
#include "layers/TranslationLayer.hpp"
#include "vfs/JavaPackVFS.hpp"

#include <functional>

namespace javapack::ui {

class InGameMenu {
public:
    using HotReloadCallback = std::function<void()>;

    void initialize(ModConfig* config, vfs::JavaPackVFS* vfs, layers::TranslationPipeline* pipeline, HotReloadCallback onReload);
    void registerLeviModMenu();
    void renderOverlayButton();
    void togglePanel() noexcept { mPanelOpen = !mPanelOpen; }
    bool isPanelOpen() const noexcept { return mPanelOpen; }

private:
    ModConfig* mConfig = nullptr;
    vfs::JavaPackVFS* mVfs = nullptr;
    layers::TranslationPipeline* mPipeline = nullptr;
    HotReloadCallback mOnReload;
    bool mPanelOpen = false;
};

} // namespace javapack::ui
