#include "loader/PackLoader.hpp"
#include "core/Arm64Hook.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <link.h>
#include <thread>

#define LOG_TAG "JavaPackLoader"

namespace fs = std::filesystem;

namespace javapack::loader {

namespace {

// Safe libc++ std::string reader that validates every pointer via mincore() before dereferencing.
// Avoids ABI crashes if Bedrock's ResourceLocation layout differs between 1.26.x builds.
bool tryReadLibcxxString(uintptr_t strAddr, std::string& out) noexcept {
    if (!CrashGuard::isReadableRange(strAddr, 24)) return false;
    const auto* raw = reinterpret_cast<const uint8_t*>(strAddr);
    const uint8_t tag = raw[0];
    if ((tag & 1u) == 0) {
        // Short string optimization (SSO): length = tag >> 1 (max 22)
        const size_t len = tag >> 1;
        if (len == 0 || len > 22) return false;
        out.assign(reinterpret_cast<const char*>(raw + 1), len);
        return true;
    } else {
        // Long string: { size_t cap, size_t size, const char* data }
        size_t len = 0;
        uintptr_t dataPtr = 0;
        std::memcpy(&len, raw + sizeof(size_t), sizeof(size_t));
        std::memcpy(&dataPtr, raw + 2 * sizeof(size_t), sizeof(uintptr_t));
        if (len == 0 || len > 512 || !CrashGuard::isReadableRange(dataPtr, len)) return false;
        out.assign(reinterpret_cast<const char*>(dataPtr), len);
        return true;
    }
}

bool tryExtractResourcePath(const void* resourceLocationPtr, std::string& outPath) noexcept {
    const uintptr_t base = reinterpret_cast<uintptr_t>(resourceLocationPtr);
    if (!CrashGuard::isReadableRange(base, 64)) return false;

    // Probe standard Core::Path / ResourceLocation string offsets (+0x08 and +0x00)
    for (uintptr_t off : {uintptr_t{0x08}, uintptr_t{0x00}, uintptr_t{0x10}}) {
        std::string candidate;
        if (tryReadLibcxxString(base + off, candidate)) {
            if (candidate.find("textures/") != std::string::npos ||
                candidate.find("font/") != std::string::npos ||
                candidate.find(".png") != std::string::npos) {
                outPath = std::move(candidate);
                return true;
            }
        }
    }
    return false;
}

using HotReloadFn = void (*)(void*);
using LoadTextureAsyncFn = void* (*)(void*, const void*, int, uint64_t, uint64_t);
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

void* detourLoadTextureAsync(void* textureGroup, const void* resourceLocation, int loadMode, uint64_t loadType, uint64_t opt) {
    if (!gOrigLoadTextureAsync) return nullptr;

    CrashGuard::runSafe("detourLoadTextureAsync", [&]() {
        const auto& cfg = PackLoader::instance().config();
        if (!cfg.modEnabled || !resourceLocation) return;

        std::string reqPath;
        if (!tryExtractResourcePath(resourceLocation, reqPath)) return;

        std::string stagedPath;
        PackLoader::instance().tryTranslateTexturePath(reqPath, stagedPath);
    });

    // Always forward the untouched original ResourceLocation pointer so Bedrock never sees a corrupted ABI struct
    return gOrigLoadTextureAsync(textureGroup, resourceLocation, loadMode, loadType, opt);
}

void detourUiSceneRender(void* uiScene, void* screenCtx, const void* frameObj) {
    if (gOrigUiSceneRender) {
        gOrigUiSceneRender(uiScene, screenCtx, frameObj);
    }
}

bool waitForMinecraftModule(int maxWaitSeconds) {
    for (int i = 0; i < maxWaitSeconds * 5; ++i) {
        bool found = false;
        dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
            if (info && info->dlpi_name && std::strstr(info->dlpi_name, "libminecraftpe.so") != nullptr) {
                *static_cast<bool*>(data) = true;
                return 1;
            }
            return 0;
        }, &found);
        if (found) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return false;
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

        // Wait until libminecraftpe.so is mapped before resolving signatures or installing hooks
        if (waitForMinecraftModule(30)) {
            mSymbols = atlas::RenderAtlasResolver::resolveFromRuntime();
            installHooks();
        } else {
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Timed out waiting for libminecraftpe.so; running in safe standby.");
        }

        mMenu.initialize(&mConfig, &mVfs, &mPipeline, [this]() { triggerHotReload(); });
        mMenu.registerLeviModMenu();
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
    if (mHooksInstalled.load()) return;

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
