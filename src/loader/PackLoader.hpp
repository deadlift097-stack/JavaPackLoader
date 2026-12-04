#pragma once

#include "atlas/RenderAtlasResolver.hpp"
#include "javapack/Config.hpp"
#include "layers/TranslationLayer.hpp"
#include "ui/InGameMenu.hpp"
#include "vfs/JavaPackVFS.hpp"

#include <atomic>
#include <mutex>
#include <string>

namespace javapack::loader {

class PackLoader {
public:
    static PackLoader& instance();

    void start();
    void rescanAndReload();
    void triggerHotReload();

    bool tryTranslateTexturePath(const std::string& bedrockPath, std::string& outRuntimeFilePath);

    ModConfig& config() noexcept { return mConfig; }
    vfs::JavaPackVFS& vfs() noexcept { return mVfs; }
    layers::TranslationPipeline& pipeline() noexcept { return mPipeline; }

private:
    PackLoader() = default;
    void installHooks();
    void startFolderWatcher();

    ModConfig mConfig;
    vfs::JavaPackVFS mVfs{128ULL * 1024ULL * 1024ULL};
    layers::TranslationPipeline mPipeline;
    ui::InGameMenu mMenu;
    atlas::ResolvedSymbols mSymbols;

    std::string mRuntimeStageDir;
    std::mutex mStageMutex;
    std::atomic<bool> mStarted{false};
    std::atomic<bool> mHooksInstalled{false};
};

} // namespace javapack::loader
