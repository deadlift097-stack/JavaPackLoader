#include "layers/TranslationLayer.hpp"
#include "javapack/CrashGuard.hpp"

#include <nlohmann/json.hpp>
#include <unordered_map>

namespace javapack::layers {

namespace {

std::string normalizePath(std::string p) {
    for (char& c : p) {
        if (c == '\\') c = '/';
    }
    if (p.rfind("textures/", 0) != 0 && p.rfind("assets/", 0) != 0) {
        p = "textures/" + p;
    }
    if (p.size() < 4 || p.substr(p.size() - 4) != ".png") {
        if (p.find('.') == std::string::npos) p += ".png";
    }
    return p;
}

// Layer 01: Namespace & Path Virtualizer (Bedrock -> Java assets/minecraft/...)
class Layer01NamespaceVirtualizer final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 0; }
    const char* name() const noexcept override { return "Namespace & Path Virtualizer"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        std::string norm = normalizePath(req.bedrockResourcePath);
        std::string candidate = "assets/minecraft/" + norm;
        if (auto asset = vfs.readJavaAsset(candidate)) {
            req.resolvedJavaPath = candidate;
            req.payload = std::move(asset->bytes);
            req.handled = true;
            return true;
        }
        return false;
    }
};

// Layer 02: Block & Item Atlas Mapper (Java textures/block/* & textures/item/* <-> Bedrock textures/blocks/* & textures/items/*)
class Layer02BlockItemAtlasMapper final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 1; }
    const char* name() const noexcept override { return "Block & Item Atlas Mapper"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        static const std::unordered_map<std::string, std::string> kBedrockToJava = {
            {"textures/blocks/grass_top.png", "assets/minecraft/textures/block/grass_block_top.png"},
            {"textures/blocks/grass_side_carried.png", "assets/minecraft/textures/block/grass_block_side.png"},
            {"textures/blocks/planks_oak.png", "assets/minecraft/textures/block/oak_planks.png"},
            {"textures/blocks/planks_spruce.png", "assets/minecraft/textures/block/spruce_planks.png"},
            {"textures/blocks/planks_birch.png", "assets/minecraft/textures/block/birch_planks.png"},
            {"textures/blocks/log_oak.png", "assets/minecraft/textures/block/oak_log.png"},
            {"textures/blocks/log_oak_top.png", "assets/minecraft/textures/block/oak_log_top.png"},
            {"textures/blocks/stonebrick.png", "assets/minecraft/textures/block/stone_bricks.png"},
            {"textures/blocks/cobblestone_mossy.png", "assets/minecraft/textures/block/mossy_cobblestone.png"},
            {"textures/blocks/leaves_oak.png", "assets/minecraft/textures/block/oak_leaves.png"},
            {"textures/items/sword_diamond.png", "assets/minecraft/textures/item/diamond_sword.png"},
            {"textures/items/pickaxe_diamond.png", "assets/minecraft/textures/item/diamond_pickaxe.png"},
            {"textures/items/apple_golden.png", "assets/minecraft/textures/item/golden_apple.png"},
            {"textures/items/ender_pearl.png", "assets/minecraft/textures/item/ender_pearl.png"},
        };

        std::string norm = normalizePath(req.bedrockResourcePath);
        std::string candidate;
        if (auto it = kBedrockToJava.find(norm); it != kBedrockToJava.end()) {
            candidate = it->second;
        } else if (norm.rfind("textures/blocks/", 0) == 0) {
            candidate = "assets/minecraft/textures/block/" + norm.substr(16);
        } else if (norm.rfind("textures/items/", 0) == 0) {
            candidate = "assets/minecraft/textures/item/" + norm.substr(15);
        }

        if (!candidate.empty()) {
            if (auto asset = vfs.readJavaAsset(candidate)) {
                req.resolvedJavaPath = candidate;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 03: Animated .mcmeta Flipbook Translator (Java .png.mcmeta -> Bedrock flipbook metadata)
class Layer03AnimatedMcmetaFlipbook final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 2; }
    const char* name() const noexcept override { return "Animated .mcmeta Flipbook Translator"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (!req.handled || req.resolvedJavaPath.empty()) return false;
        std::string mcmetaPath = req.resolvedJavaPath + ".mcmeta";
        auto meta = vfs.readJavaAsset(mcmetaPath);
        if (!meta) return false;

        auto j = nlohmann::json::parse(meta->bytes.begin(), meta->bytes.end(), nullptr, false);
        if (!j.is_discarded() && j.contains("animation") && j["animation"].is_object()) {
            req.isAnimatedFlipbook = true;
            req.frameTimeTicks = j["animation"].value("frametime", 1);
            req.interpolate = j["animation"].value("interpolate", false);
            return true;
        }
        return false;
    }
};

// Layer 04: Biome Colormap & Tint Bridge (GrassTessellationPolicy & FoliageTessellationPolicy)
class Layer04BiomeColormapTint final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 3; }
    const char* name() const noexcept override { return "Biome Colormap & Tint Bridge"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        if (req.bedrockResourcePath.find("colormap/grass") != std::string::npos ||
            req.bedrockResourcePath.find("colormap/foliage") != std::string::npos) {
            std::string candidate = "assets/minecraft/" + normalizePath(req.bedrockResourcePath);
            if (auto asset = vfs.readJavaAsset(candidate)) {
                req.resolvedJavaPath = candidate;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 05: Connected Textures & Blockstate UV Adapter (OptiFine CTM / blockstates -> BlockTessellator)
class Layer05ConnectedTexturesUV final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 4; }
    const char* name() const noexcept override { return "Connected Textures & Blockstate UV Adapter"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        std::string norm = normalizePath(req.bedrockResourcePath);
        if (norm.rfind("textures/blocks/glass", 0) == 0) {
            std::string ctmPath = "assets/minecraft/optifine/ctm/glass/0.png";
            if (auto asset = vfs.readJavaAsset(ctmPath)) {
                req.resolvedJavaPath = ctmPath;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 06: GUI, HUD & Nine-Slice UI Scaler (Java textures/gui/* -> Bedrock UIScene / HudScreenController)
class Layer06GuiHudNineSlice final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 5; }
    const char* name() const noexcept override { return "GUI, HUD & Nine-Slice UI Scaler"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        if (req.bedrockResourcePath.find("gui/") != std::string::npos) {
            std::string candidate = "assets/minecraft/textures/gui/widgets.png";
            if (req.bedrockResourcePath.find("icons") != std::string::npos) {
                candidate = "assets/minecraft/textures/gui/icons.png";
            }
            if (auto asset = vfs.readJavaAsset(candidate)) {
                req.resolvedJavaPath = candidate;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 07: Entity, Banner & Shield Atlas Remapper (BannerRenderer & ShieldRenderer)
class Layer07EntityBannerShield final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 6; }
    const char* name() const noexcept override { return "Entity, Banner & Shield Atlas Remapper"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        if (req.bedrockResourcePath.find("entity/") != std::string::npos) {
            std::string candidate = "assets/minecraft/" + normalizePath(req.bedrockResourcePath);
            if (auto asset = vfs.readJavaAsset(candidate)) {
                req.resolvedJavaPath = candidate;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 08: LabPBR / SeusPBR to RenderDragon MER Translator (_s.png / _n.png -> _mer.png)
class Layer08LabPbrToMer final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 7; }
    const char* name() const noexcept override { return "LabPBR to RenderDragon MER Translator"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        const std::string& p = req.bedrockResourcePath;
        auto pos = p.rfind("_mer.png");
        if (pos != std::string::npos) {
            std::string base = p.substr(0, pos);
            std::string specPath = "assets/minecraft/" + normalizePath(base + "_s.png");
            if (auto asset = vfs.readJavaAsset(specPath)) {
                req.resolvedJavaPath = specPath;
                req.payload = std::move(asset->bytes);
                req.isMerTexture = true;
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 09: Font, Glyph & Unicode Atlas Bridge (TrueTypeFont & SubmitGlyphImagesToGPU_Backend)
class Layer09FontGlyphBridge final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 8; }
    const char* name() const noexcept override { return "Font, Glyph & Unicode Atlas Bridge"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        if (req.bedrockResourcePath.find("font/") != std::string::npos ||
            req.bedrockResourcePath.find("default8") != std::string::npos) {
            std::string candidate = "assets/minecraft/textures/font/ascii.png";
            if (auto asset = vfs.readJavaAsset(candidate)) {
                req.resolvedJavaPath = candidate;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

// Layer 10: Skybox, Environment & Particle Translator (SkyboxConfig, Weather, ParticleTrackingSystem)
class Layer10SkyboxEnvParticle final : public ITranslationLayer {
public:
    size_t index() const noexcept override { return 9; }
    const char* name() const noexcept override { return "Skybox, Environment & Particle Translator"; }
    bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) override {
        if (req.handled) return false;
        if (req.bedrockResourcePath.find("environment/") != std::string::npos ||
            req.bedrockResourcePath.find("particle/") != std::string::npos ||
            req.bedrockResourcePath.find("sky") != std::string::npos) {
            std::string candidate = "assets/minecraft/" + normalizePath(req.bedrockResourcePath);
            if (auto asset = vfs.readJavaAsset(candidate)) {
                req.resolvedJavaPath = candidate;
                req.payload = std::move(asset->bytes);
                req.handled = true;
                return true;
            }
        }
        return false;
    }
};

} // namespace

TranslationPipeline::TranslationPipeline() {
    mLayers.push_back(std::make_unique<Layer01NamespaceVirtualizer>());
    mLayers.push_back(std::make_unique<Layer02BlockItemAtlasMapper>());
    mLayers.push_back(std::make_unique<Layer03AnimatedMcmetaFlipbook>());
    mLayers.push_back(std::make_unique<Layer04BiomeColormapTint>());
    mLayers.push_back(std::make_unique<Layer05ConnectedTexturesUV>());
    mLayers.push_back(std::make_unique<Layer06GuiHudNineSlice>());
    mLayers.push_back(std::make_unique<Layer07EntityBannerShield>());
    mLayers.push_back(std::make_unique<Layer08LabPbrToMer>());
    mLayers.push_back(std::make_unique<Layer09FontGlyphBridge>());
    mLayers.push_back(std::make_unique<Layer10SkyboxEnvParticle>());
}

bool TranslationPipeline::process(const std::string& bedrockPath, const LayerToggles& toggles, vfs::JavaPackVFS& vfs, TranslationRequest& outReq) {
    outReq = TranslationRequest{};
    outReq.bedrockResourcePath = bedrockPath;

    CrashGuard::runSafe("TranslationPipeline::process", [&]() {
        for (const auto& layer : mLayers) {
            if (!toggles.isEnabled(layer->index())) continue;
            layer->translate(outReq, vfs);
        }
    });
    return outReq.handled;
}

} // namespace javapack::layers
