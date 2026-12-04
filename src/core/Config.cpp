#include "javapack/Config.hpp"
#include "javapack/CrashGuard.hpp"

#include <fstream>
#include <nlohmann/json.hpp>

namespace javapack {

bool ModConfig::loadFromFile(const std::string& path) {
    return CrashGuard::runSafe("Config::loadFromFile", [&]() {
        std::ifstream ifs(path);
        if (!ifs.is_open()) return;
        nlohmann::json j = nlohmann::json::parse(ifs, nullptr, false);
        if (j.is_discarded() || !j.is_object()) return;

        modEnabled = j.value("modEnabled", modEnabled);
        autoEnableNewPacks = j.value("autoEnableNewPacks", autoEnableNewPacks);
        safeFallbackOnError = j.value("safeFallbackOnError", safeFallbackOnError);
        autoHotReloadOnChange = j.value("autoHotReloadOnChange", autoHotReloadOnChange);
        showInGameHudButton = j.value("showInGameHudButton", showInGameHudButton);
        maxCacheMegabytes = j.value("maxCacheMegabytes", maxCacheMegabytes);
        packsFolderPath = j.value("packsFolderPath", packsFolderPath);

        if (j.contains("layers") && j["layers"].is_object()) {
            const auto& l = j["layers"];
            layers.layer01NamespaceVirtualizer = l.value("01_namespace_virtualizer", true);
            layers.layer02BlockItemAtlasMapper = l.value("02_block_item_atlas", true);
            layers.layer03AnimatedMcmetaFlipbook = l.value("03_mcmeta_flipbook", true);
            layers.layer04BiomeColormapTint = l.value("04_biome_colormap", true);
            layers.layer05ConnectedTexturesUV = l.value("05_connected_textures_uv", true);
            layers.layer06GuiHudNineSlice = l.value("06_gui_hud_nineslice", true);
            layers.layer07EntityBannerShield = l.value("07_entity_banner_shield", true);
            layers.layer08LabPbrToMer = l.value("08_labpbr_to_mer", true);
            layers.layer09FontGlyphBridge = l.value("09_font_glyph_bridge", true);
            layers.layer10SkyboxEnvParticle = l.value("10_skybox_env_particle", true);
        }

        if (j.contains("packs") && j["packs"].is_array()) {
            packs.clear();
            for (const auto& p : j["packs"]) {
                if (!p.is_object()) continue;
                PackEntry e;
                e.fileName = p.value("fileName", "");
                e.displayName = p.value("displayName", e.fileName);
                e.description = p.value("description", "");
                e.packFormat = p.value("packFormat", 0);
                e.enabled = p.value("enabled", true);
                e.priority = p.value("priority", 0);
                if (!e.fileName.empty()) packs.push_back(std::move(e));
            }
        }
    });
}

bool ModConfig::saveToFile(const std::string& path) const {
    return CrashGuard::runSafe("Config::saveToFile", [&]() {
        nlohmann::json j;
        j["modEnabled"] = modEnabled;
        j["autoEnableNewPacks"] = autoEnableNewPacks;
        j["safeFallbackOnError"] = safeFallbackOnError;
        j["autoHotReloadOnChange"] = autoHotReloadOnChange;
        j["showInGameHudButton"] = showInGameHudButton;
        j["maxCacheMegabytes"] = maxCacheMegabytes;
        j["packsFolderPath"] = packsFolderPath;
        j["layers"] = {
            {"01_namespace_virtualizer", layers.layer01NamespaceVirtualizer},
            {"02_block_item_atlas", layers.layer02BlockItemAtlasMapper},
            {"03_mcmeta_flipbook", layers.layer03AnimatedMcmetaFlipbook},
            {"04_biome_colormap", layers.layer04BiomeColormapTint},
            {"05_connected_textures_uv", layers.layer05ConnectedTexturesUV},
            {"06_gui_hud_nineslice", layers.layer06GuiHudNineSlice},
            {"07_entity_banner_shield", layers.layer07EntityBannerShield},
            {"08_labpbr_to_mer", layers.layer08LabPbrToMer},
            {"09_font_glyph_bridge", layers.layer09FontGlyphBridge},
            {"10_skybox_env_particle", layers.layer10SkyboxEnvParticle},
        };
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& p : packs) {
            arr.push_back({
                {"fileName", p.fileName},
                {"displayName", p.displayName},
                {"description", p.description},
                {"packFormat", p.packFormat},
                {"enabled", p.enabled},
                {"priority", p.priority},
            });
        }
        j["packs"] = std::move(arr);

        std::ofstream ofs(path);
        if (ofs.is_open()) {
            ofs << j.dump(2);
        }
    });
}

} // namespace javapack
