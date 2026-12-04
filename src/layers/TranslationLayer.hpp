#pragma once

#include "javapack/Config.hpp"
#include "vfs/JavaPackVFS.hpp"

#include <memory>
#include <string>
#include <vector>

namespace javapack::layers {

struct TranslationRequest {
    std::string bedrockResourcePath;
    std::string resolvedJavaPath;
    std::vector<uint8_t> payload;
    bool handled = false;
    bool isAnimatedFlipbook = false;
    int frameTimeTicks = 1;
    bool interpolate = false;
    bool isMerTexture = false;
};

class ITranslationLayer {
public:
    virtual ~ITranslationLayer() = default;
    [[nodiscard]] virtual size_t index() const noexcept = 0;
    [[nodiscard]] virtual const char* name() const noexcept = 0;
    virtual bool translate(TranslationRequest& req, vfs::JavaPackVFS& vfs) = 0;
};

class TranslationPipeline {
public:
    TranslationPipeline();
    bool process(const std::string& bedrockPath, const LayerToggles& toggles, vfs::JavaPackVFS& vfs, TranslationRequest& outReq);
    const std::vector<std::unique_ptr<ITranslationLayer>>& layers() const noexcept { return mLayers; }

private:
    std::vector<std::unique_ptr<ITranslationLayer>> mLayers;
};

} // namespace javapack::layers
