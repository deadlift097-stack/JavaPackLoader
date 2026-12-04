#include "atlas/RenderAtlasResolver.hpp"
#include "javapack/Config.hpp"
#include "javapack/CrashGuard.hpp"
#include "layers/TranslationLayer.hpp"
#include "ui/InGameMenu.hpp"
#include "vfs/JavaPackVFS.hpp"

#include <android/log.h>
#include <atomic>
#include <memory>
#include <string>
#include <thread>

#define LOG_TAG "JavaPackLoader"

namespace javapack {

namespace {

std::unique_ptr<ModConfig> gConfig;
std::unique_ptr<vfs::JavaPackVFS> gVfs;
std::unique_ptr<layers::TranslationPipeline> gPipeline;
std::unique_ptr<ui::InGameMenu> gMenu;
atlas::ResolvedSymbols gSymbols;

std::atomic<bool> gInitialized{false};
void* gMinecraftGamePtr = nullptr;

using HotReloadFn = void (*)(void*);

void triggerSafeHotReload() {
    CrashGuard::runSafe("triggerSafeHotReload", []() {
        if (!gMinecraftGamePtr || !gSymbols.hotReloadTextureAtlases) return;
        uintptr_t fnAddr = *gSymbols.hotReloadTextureAtlases;
        if (!CrashGuard::isExecutableAddress(fnAddr)) return;
        reinterpret_cast<HotReloadFn>(fnAddr)(gMinecraftGamePtr);
    });
}

void initializeRuntime() {
    if (gInitialized.exchange(true)) return;

    CrashGuard::runSafe("initializeRuntime", []() {
        gConfig = std::make_unique<ModConfig>();
        gVfs = std::make_unique<vfs::JavaPackVFS>(128ULL * 1024ULL * 1024ULL);
        gPipeline = std::make_unique<layers::TranslationPipeline>();
        gMenu = std::make_unique<ui::InGameMenu>();

        std::string packsDir = gVfs->ensurePacksDirectory("");
        std::string configPath = packsDir + "/javapackloader_config.json";
        gConfig->packsFolderPath = packsDir;
        gConfig->loadFromFile(configPath);
        gConfig->packs = gVfs->scanPacks(packsDir, gConfig->packs);
        gConfig->saveToFile(configPath);
        gVfs->setActivePacks(gConfig->packs);

        gSymbols = atlas::RenderAtlasResolver::resolveFromRuntime();
        gMenu->initialize(gConfig.get(), gVfs.get(), gPipeline.get(), triggerSafeHotReload);
        gMenu->registerLeviModMenu();

        __android_log_print(
            ANDROID_LOG_INFO,
            LOG_TAG,
            "Initialized JavaPackLoader. Packs dir: %s | Found packs: %zu | Atlas base: 0x%lx",
            packsDir.c_str(),
            gConfig->packs.size(),
            static_cast<unsigned long>(gSymbols.moduleBase)
        );
    });
}

} // namespace

} // namespace javapack

__attribute__((constructor)) static void onLibraryLoad() {
    std::thread([]() {
        javapack::initializeRuntime();
    }).detach();
}
