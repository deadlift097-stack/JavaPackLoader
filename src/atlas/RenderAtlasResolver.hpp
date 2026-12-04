#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

namespace javapack::atlas {

struct AtlasSymbol {
    const char* name;
    uintptr_t fallbackOffset;
    const char* pattern;
};

struct ResolvedSymbols {
    uintptr_t moduleBase = 0;
    size_t moduleSize = 0;

    std::optional<uintptr_t> hotReloadTextureAtlases;
    std::optional<uintptr_t> loadTextureAsync;
    std::optional<uintptr_t> registerTexture;
    std::optional<uintptr_t> registerAtlas;
    std::optional<uintptr_t> getTextureImageSize;
    std::optional<uintptr_t> bannerSetupAtlas;
    std::optional<uintptr_t> shieldSetupAtlas;
    std::optional<uintptr_t> uiSceneRender;
    std::optional<uintptr_t> registerRenderers;
    std::optional<uintptr_t> blockTessellatorCtor;

    // VTables from Bedrock Render Atlas catalog
    uintptr_t vtableTextureAtlas = 0x13a54088;
    uintptr_t vtableTextureGroup = 0x139dc3b0;
    uintptr_t vtableHudScreenController = 0x139bc940;
    uintptr_t vtableRenderingResourcePackJsonConfig = 0x139daab8;
};

class RenderAtlasResolver {
public:
    static ResolvedSymbols resolveFromRuntime() noexcept;
    static std::optional<uintptr_t> findPattern(uintptr_t base, size_t size, const char* idaPattern) noexcept;
};

} // namespace javapack::atlas
