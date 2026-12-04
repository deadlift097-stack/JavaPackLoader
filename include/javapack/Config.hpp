#pragma once

#include <array>
#include <string>
#include <vector>

namespace javapack {

struct PackEntry {
    std::string fileName;
    std::string displayName;
    std::string description;
    int packFormat = 0;
    bool enabled = true;
    int priority = 0;
};

struct LayerToggles {
    bool layer01NamespaceVirtualizer = true;
    bool layer02BlockItemAtlasMapper = true;
    bool layer03AnimatedMcmetaFlipbook = true;
    bool layer04BiomeColormapTint = true;
    bool layer05ConnectedTexturesUV = true;
    bool layer06GuiHudNineSlice = true;
    bool layer07EntityBannerShield = true;
    bool layer08LabPbrToMer = true;
    bool layer09FontGlyphBridge = true;
    bool layer10SkyboxEnvParticle = true;

    [[nodiscard]] bool isEnabled(size_t idx) const noexcept {
        switch (idx) {
            case 0: return layer01NamespaceVirtualizer;
            case 1: return layer02BlockItemAtlasMapper;
            case 2: return layer03AnimatedMcmetaFlipbook;
            case 3: return layer04BiomeColormapTint;
            case 4: return layer05ConnectedTexturesUV;
            case 5: return layer06GuiHudNineSlice;
            case 6: return layer07EntityBannerShield;
            case 7: return layer08LabPbrToMer;
            case 8: return layer09FontGlyphBridge;
            case 9: return layer10SkyboxEnvParticle;
            default: return false;
        }
    }
};

struct ModConfig {
    bool modEnabled = true;
    bool autoEnableNewPacks = true;
    bool safeFallbackOnError = true;
    bool autoHotReloadOnChange = true;
    bool showInGameHudButton = true;
    size_t maxCacheMegabytes = 128;
    std::string packsFolderPath;
    std::vector<PackEntry> packs;
    LayerToggles layers;

    bool loadFromFile(const std::string& path);
    bool saveToFile(const std::string& path) const;
};

} // namespace javapack
