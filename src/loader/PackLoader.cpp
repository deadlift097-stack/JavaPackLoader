#include "loader/PackLoader.hpp"
#include "core/Arm64Hook.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

#define LOG_TAG "JavaPackLoader"

namespace fs = std::filesystem;

namespace javapack::loader {

namespace {

// Bedrock ResourceLocation layout (std::string mPath at offset +0x08 in standard MSVC/Clang ARM64 layout,
// or inline/first member). We validate string invariants safely before reading.
struct BedrockResourceLocation {
    int32_t mFileSystem = 0;
    int32_t mPad = 0;
    std::string mPath;
};

using HotReloadFn = void (*)(void*);
using LoadTextureAsyncFn = void* (*)(void*, const BedrockResourceLocation&, int, uint64_t, uint64_t);
using UiSceneRenderFn = void (*)(void*, void*, const void*);

HotReloadFn gOrigHotReload = nullptr;
LoadTextureAsyncFn gOrigLoadTextureAsync = nullptr;
UiSceneRenderFn gOrigUiSceneRender = nullptr;
void* gMinecraftGamePtr = nullptr;

void detourHotReload(void* minecraftGame) {
    gMinecraftGamePtr = minecraftGame;
    if (gOrigHotReload) {
        gOrigHotReload(minecraftGame);
    }
}

void* detourLoadTextureAsync(void* textureGroup, const BedrockResourceLocation& loc, int loadMode, uint64_t loadType, uint64_t opt) {
    if (!gOrigLoadTextureAsync) return nullptr;

    std::string translatedPath;
    bool replaced = false;

    CrashGuard::runSafe("detourLoadTextureAsync", [&]() {
        const auto& cfg = PackLoader::instance().config();
        if (!cfg.modEnabled) return;

        // Safe bounds check before reading loc.mPath
        if (!CrashGuard::isReadableRange(reinterpret_cast<uintptr_t>(&loc), sizeof(BedrockResourceLocation))) {
            return;
        }
        const size_t len = loc.mPath.size();
        if (len == 0 || len > 512) return;

        std::string reqPath = loc.mPath;
        if (PackLoader::instance().tryTranslateTexturePath(reqPath, translatedPath)) {
            replaced = true;
        }
    });

    if (replaced && !translatedPath.empty()) {
        BedrockResourceLocation overrideLoc = loc;
        overrideLoc.mPath = translatedPath;
        return gOrigLoadTextureAsync(textureGroup, overrideLoc, loadMode, loadType, opt);
    }
    return gOrigLoadTextureAsync(textureGroup, loc, loadMode, loadType, opt);
}

void detourUiSceneRender(void* uiScene, void* screenCtx, const void* frameObj) {
    if (gOrigUiSceneRender) {
        gOrigUiSceneRender(uiScene, screenCtx, frameObj);
    }
}

} // namespace

PackLoader& PackLoader::instance() {
    static PackLoader inst;
    return inst;
}

void PackLoader::start() {
    if (mStarted.exchange(true)) return;

    CrashGuard::runSafe("PackLoader::start", [this]() {
        std::string packsDir = mVfs.ensurePacksDirectory("");
        std::string configPath = packsDir + "/javapackloader_config.json";
        mRuntimeStageDir = packsDir + "/.runtime_cache";

        std::error_code ec;
        fs::create_directories(mRuntimeStageDir, ec);

        mConfig.packsFolderPath = packsDir;
        mConfig.loadFromFile(configPath);
        mConfig.packs = mVfs.scanPacks(packsDir, mConfig.packs);

        if (mConfig.autoEnableNewPacks) {
            for (auto& p : mConfig.packs) {
                if (!p.enabled) p.enabled = true;
            }
        }
        mConfig.saveToFile(configPath);
        mVfs.setActivePacks(mConfig.packs);

        mSymbols = atlas::RenderAtlasResolver::resolveFromRuntime();
        mMenu.initialize(&mConfig, &mVfs, &mPipeline, [this]() { triggerHotReload(); });
        mMenu.registerLeviModMenu();

        installHooks();
        startFolderWatcher();

        __android_log_print(
            ANDROID_LOG_INFO,
            LOG_TAG,
            "JavaPackLoader active. Folder: %s | Packs loaded: %zu | Hooks: %s",
            packsDir.c_str(),
            mConfig.packs.size(),
            mHooksInstalled.load() ? "installed" : "safe-standby"
        );
    });
}

void PackLoader::installHooks() {
    if (mHooksInstalled.exchange(true)) return;

    bool anyHooked = false;
    if (mSymbols.hotReloadTextureAtlases) {
        anyHooked |= hook::Arm64Hook::install(
            *mSymbols.hotReloadTextureAtlases,
            reinterpret_cast<void*>(&detourHotReload),
            reinterpret_cast<void**>(&gOrigHotReload)
        );
    }
    if (mSymbols.loadTextureAsync) {
        anyHooked |= hook::Arm64Hook::install(
            *mSymbols.loadTextureAsync,
            reinterpret_cast<void*>(&detourLoadTextureAsync),
            reinterpret_cast<void**>(&gOrigLoadTextureAsync)
        );
    }
    if (mSymbols.uiSceneRender) {
        anyHooked |= hook::Arm64Hook::install(
            *mSymbols.uiSceneRender,
            reinterpret_cast<void*>(&detourUiSceneRender),
            reinterpret_cast<void**>(&gOrigUiSceneRender)
        );
    }
    mHooksInstalled.store(anyHooked);
}

void PackLoader::rescanAndReload() {
    CrashGuard::runSafe("PackLoader::rescanAndReload", [this]() {
        mConfig.packs = mVfs.scanPacks(mConfig.packsFolderPath, mConfig.packs);
        if (mConfig.autoEnableNewPacks) {
            for (auto& p : mConfig.packs) {
                if (!p.enabled) p.enabled = true;
            }
        }
        mConfig.saveToFile(mConfig.packsFolderPath + "/javapackloader_config.json");
        mVfs.setActivePacks(mConfig.packs);
        triggerHotReload();
    });
}

void PackLoader::triggerHotReload() {
    CrashGuard::runSafe("PackLoader::triggerHotReload", []() {
        if (gMinecraftGamePtr && gOrigHotReload) {
            gOrigHotReload(gMinecraftGamePtr);
        }
    });
}

bool PackLoader::tryTranslateTexturePath(const std::string& bedrockPath, std::string& outRuntimeFilePath) {
    layers::TranslationRequest req;
    if (!mPipeline.process(bedrockPath, mConfig.layers, mVfs, req) || !req.handled || req.payload.empty()) {
        return false;
    }

    // Stage translated bytes in memory-backed cache path for Bedrock's texture loader
    std::lock_guard<std::mutex> lock(mStageMutex);
    const size_t h = std::hash<std::string>{}(req.resolvedJavaPath);
    fs::path staged = fs::path(mRuntimeStageDir) / (std::to_string(h) + ".png");
    if (!fs::exists(staged)) {
        std::ofstream ofs(staged, std::ios::binary);
        if (!ofs.is_open()) return false;
        ofs.write(reinterpret_cast<const char*>(req.payload.data()), static_cast<std::streamsize>(req.payload.size()));
    }
    outRuntimeFilePath = staged.string();
    return true;
}

void PackLoader::startFolderWatcher() {
    std::thread([this]() {
        size_t lastCount = mConfig.packs.size();
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            if (!mConfig.autoHotReloadOnChange) continue;
            auto scanned = mVfs.scanPacks(mConfig.packsFolderPath, mConfig.packs);
            if (scanned.size() != lastCount) {
                lastCount = scanned.size();
                rescanAndReload();
            }
        }
    }).detach();
}

} // namespace javapack::loader
