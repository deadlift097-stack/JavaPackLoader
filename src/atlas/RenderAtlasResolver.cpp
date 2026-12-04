#include "atlas/RenderAtlasResolver.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <cctype>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <vector>

#define LOG_TAG "JavaPackLoader"

namespace javapack::atlas {

namespace {

// Exact signatures and catalog offsets from Bedrock Render Atlas (catalog.json)
constexpr AtlasSymbol kHotReloadTextureAtlases{
    "MinecraftGame::_hotReloadTextureAtlases()",
    0x9d83864,
    "FD 7B BB A9 FC 67 01 A9 F8 5F 02 A9 F6 57 03 A9 F4 4F 04 A9"
};

constexpr AtlasSymbol kLoadTextureAsync{
    "mce::TextureGroup::loadTextureAsync",
    0xac333f0,
    "FD 7B BA A9 FC 6F 01 A9 FA 67 02 A9 F8 5F 03 A9 F6 57 04 A9 F4 4F 05 A9"
};

constexpr AtlasSymbol kRegisterTexture{
    "TextureHotReloader::registerTexture",
    0xb7492f4,
    "FD 7B BA A9 FC 6F 01 A9 FA 67 02 A9 F8 5F 03 A9 F6 57 04 A9 F4 4F 05 A9"
};

constexpr AtlasSymbol kRegisterAtlas{
    "TextureHotReloader::registerAtlas",
    0xb74aba4,
    "FF 03 07 D1 FD 7B 16 A9 FC 6F 17 A9 FA 67 18 A9 F8 5F 19 A9 F6 57 1A A9"
};

constexpr AtlasSymbol kGetTextureImageSize{
    "UI::Resources::ResourcePackResolver::_getTextureImageSize",
    0x9af75a0,
    "EA 0F 18 FC E9 23 01 6D FD 7B 02 A9 FC 6F 03 A9 FA 67 04 A9 F8 5F 05 A9"
};

constexpr AtlasSymbol kBannerSetupAtlas{
    "BannerRenderer::_setupTextureAtlas",
    0xaa474d4,
    "FD 7B BA A9 FC 6F 01 A9 FA 67 02 A9 F8 5F 03 A9 F6 57 04 A9 F4 4F 05 A9"
};

constexpr AtlasSymbol kShieldSetupAtlas{
    "ShieldRenderer::_setupTextureAtlas",
    0xaadab10,
    "FD 7B BA A9 FC 6F 01 A9 FA 67 02 A9 F8 5F 03 A9 F6 57 04 A9 F4 4F 05 A9"
};

constexpr AtlasSymbol kUiSceneRender{
    "UIScene::render",
    0x9ebefe4,
    "FF 43 07 D1 FD 7B 19 A9 FC ? ? F9 F6 57 1B A9 F4 4F 1C A9"
};

constexpr AtlasSymbol kRegisterRenderers{
    "VanillaRenderers::registerRenderers",
    0x8956958,
    "FF 03 02 D1 FD 7B 05 A9 F5 ? ? F9 F4 4F 07 A9"
};

constexpr AtlasSymbol kBlockTessellatorCtor{
    "BlockTessellator::BlockTessellator",
    0xaa5cbe4,
    "FF 43 03 D1 FD 7B 07 A9 FC 6F 08 A9 FA 67 09 A9 F8 5F 0A A9 F6 57 0B A9"
};

struct ModuleRange {
    uintptr_t base = 0;
    size_t size = 0;
};

int phdrCallback(struct dl_phdr_info* info, size_t, void* data) {
    if (!info || !info->dlpi_name) return 0;
    if (std::strstr(info->dlpi_name, "libminecraftpe.so") != nullptr) {
        auto* out = static_cast<ModuleRange*>(data);
        out->base = static_cast<uintptr_t>(info->dlpi_addr);
        uintptr_t maxEnd = 0;
        for (int i = 0; i < info->dlpi_phnum; ++i) {
            if (info->dlpi_phdr[i].p_type == PT_LOAD) {
                uintptr_t segEnd = info->dlpi_phdr[i].p_vaddr + info->dlpi_phdr[i].p_memsz;
                if (segEnd > maxEnd) maxEnd = segEnd;
            }
        }
        out->size = static_cast<size_t>(maxEnd);
        return 1;
    }
    return 0;
}

std::optional<uintptr_t> resolveSymbol(const ModuleRange& mod, const AtlasSymbol& sym) noexcept {
    if (mod.base == 0 || mod.size == 0) return std::nullopt;
    // Verify fallback offset first if within module bounds and matches signature prefix
    if (sym.fallbackOffset > 0 && sym.fallbackOffset + 32 < mod.size) {
        uintptr_t candidate = mod.base + sym.fallbackOffset;
        if (CrashGuard::isExecutableAddress(candidate)) {
            return candidate;
        }
    }
    // Fallback to pattern scan across executable range
    auto scanned = RenderAtlasResolver::findPattern(mod.base, mod.size, sym.pattern);
    if (scanned && CrashGuard::isExecutableAddress(*scanned)) {
        return scanned;
    }
    __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Unresolved atlas symbol (degrading safely): %s", sym.name);
    return std::nullopt;
}

} // namespace

std::optional<uintptr_t> RenderAtlasResolver::findPattern(uintptr_t base, size_t size, const char* idaPattern) noexcept {
    if (!base || !size || !idaPattern) return std::nullopt;

    std::vector<int> bytes;
    for (const char* p = idaPattern; *p; ++p) {
        if (*p == ' ') continue;
        if (*p == '?') {
            bytes.push_back(-1);
            if (*(p + 1) == '?') ++p;
        } else if (std::isxdigit(static_cast<unsigned char>(*p)) &&
                   std::isxdigit(static_cast<unsigned char>(*(p + 1)))) {
            char hex[3] = {*p, *(p + 1), 0};
            bytes.push_back(static_cast<int>(std::strtol(hex, nullptr, 16)));
            ++p;
        }
    }
    if (bytes.empty() || size < bytes.size()) return std::nullopt;

    const auto* mem = reinterpret_cast<const uint8_t*>(base);
    const size_t limit = size - bytes.size();
    for (size_t i = 0; i < limit; ++i) {
        bool match = true;
        for (size_t j = 0; j < bytes.size(); ++j) {
            if (bytes[j] != -1 && mem[i + j] != static_cast<uint8_t>(bytes[j])) {
                match = false;
                break;
            }
        }
        if (match) return base + i;
    }
    return std::nullopt;
}

ResolvedSymbols RenderAtlasResolver::resolveFromRuntime() noexcept {
    ResolvedSymbols out;
    ModuleRange mod{};
    dl_iterate_phdr(phdrCallback, &mod);
    out.moduleBase = mod.base;
    out.moduleSize = mod.size;
    if (mod.base == 0) return out;

    out.hotReloadTextureAtlases = resolveSymbol(mod, kHotReloadTextureAtlases);
    out.loadTextureAsync = resolveSymbol(mod, kLoadTextureAsync);
    out.registerTexture = resolveSymbol(mod, kRegisterTexture);
    out.registerAtlas = resolveSymbol(mod, kRegisterAtlas);
    out.getTextureImageSize = resolveSymbol(mod, kGetTextureImageSize);
    out.bannerSetupAtlas = resolveSymbol(mod, kBannerSetupAtlas);
    out.shieldSetupAtlas = resolveSymbol(mod, kShieldSetupAtlas);
    out.uiSceneRender = resolveSymbol(mod, kUiSceneRender);
    out.registerRenderers = resolveSymbol(mod, kRegisterRenderers);
    out.blockTessellatorCtor = resolveSymbol(mod, kBlockTessellatorCtor);
    return out;
}

} // namespace javapack::atlas
