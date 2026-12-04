#include "atlas/RenderAtlasResolver.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <cctype>
#include <cstring>
#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#include <vector>

#define LOG_TAG "JavaPackLoader"

namespace javapack::atlas {

namespace {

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

struct ExecSegment {
    uintptr_t start = 0;
    size_t size = 0;
};

struct ModuleInfo {
    uintptr_t base = 0;
    size_t totalSpan = 0;
    std::vector<ExecSegment> execSegments;
};

std::vector<int> parsePattern(const char* idaPattern) {
    std::vector<int> bytes;
    if (!idaPattern) return bytes;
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
    return bytes;
}

bool matchesAt(uintptr_t addr, const std::vector<int>& pat) noexcept {
    if (pat.empty() || !CrashGuard::isReadableRange(addr, pat.size())) return false;
    const auto* mem = reinterpret_cast<const uint8_t*>(addr);
    for (size_t j = 0; j < pat.size(); ++j) {
        if (pat[j] != -1 && mem[j] != static_cast<uint8_t>(pat[j])) {
            return false;
        }
    }
    return true;
}

int phdrCallback(struct dl_phdr_info* info, size_t, void* data) {
    if (!info || !info->dlpi_name) return 0;
    if (std::strstr(info->dlpi_name, "libminecraftpe.so") != nullptr) {
        auto* out = static_cast<ModuleInfo*>(data);
        out->base = static_cast<uintptr_t>(info->dlpi_addr);
        uintptr_t maxEnd = 0;
        for (int i = 0; i < info->dlpi_phnum; ++i) {
            const auto& ph = info->dlpi_phdr[i];
            if (ph.p_type == PT_LOAD) {
                uintptr_t segEnd = ph.p_vaddr + ph.p_memsz;
                if (segEnd > maxEnd) maxEnd = segEnd;
                // Only scan readable + executable code segments (never unmapped gaps or guard pages)
                if ((ph.p_flags & PF_X) && (ph.p_flags & PF_R) && ph.p_memsz > 0) {
                    out->execSegments.push_back({out->base + ph.p_vaddr, static_cast<size_t>(ph.p_memsz)});
                }
            }
        }
        out->totalSpan = static_cast<size_t>(maxEnd);
        return 1;
    }
    return 0;
}

std::optional<uintptr_t> resolveSymbol(const ModuleInfo& mod, const AtlasSymbol& sym) noexcept {
    if (mod.base == 0 || mod.execSegments.empty()) return std::nullopt;
    auto pat = parsePattern(sym.pattern);
    if (pat.empty()) return std::nullopt;

    // 1. Check catalog offset ONLY if the bytes at that address actually match the signature!
    if (sym.fallbackOffset > 0 && sym.fallbackOffset + pat.size() < mod.totalSpan) {
        uintptr_t candidate = mod.base + sym.fallbackOffset;
        if (matchesAt(candidate, pat) && CrashGuard::isExecutableAddress(candidate)) {
            return candidate;
        }
    }

    // 2. Otherwise scan only mapped PF_R | PF_X segments
    for (const auto& seg : mod.execSegments) {
        auto found = RenderAtlasResolver::findPattern(seg.start, seg.size, sym.pattern);
        if (found && CrashGuard::isExecutableAddress(*found)) {
            return found;
        }
    }

    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Symbol not matched on this MC version (safe skip): %s", sym.name);
    return std::nullopt;
}

} // namespace

std::optional<uintptr_t> RenderAtlasResolver::findPattern(uintptr_t base, size_t size, const char* idaPattern) noexcept {
    if (!base || !size || !idaPattern) return std::nullopt;
    auto bytes = parsePattern(idaPattern);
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
    ModuleInfo mod{};
    dl_iterate_phdr(phdrCallback, &mod);
    out.moduleBase = mod.base;
    out.moduleSize = mod.totalSpan;
    if (mod.base == 0 || mod.execSegments.empty()) return out;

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
