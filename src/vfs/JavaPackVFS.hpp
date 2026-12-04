#pragma once

#include "javapack/Config.hpp"

#include <cstdint>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace javapack::vfs {

struct VirtualAsset {
    std::string sourcePack;
    std::string javaPath;
    std::vector<uint8_t> bytes;
};

class JavaPackVFS {
public:
    explicit JavaPackVFS(size_t maxCacheBytes = 128 * 1024 * 1024);

    // Ensures "java resource packs" directory exists and scans .zip / folder packs without converting to .mcpack
    std::string ensurePacksDirectory(const std::string& preferredBaseDir);
    std::vector<PackEntry> scanPacks(const std::string& packsDir, const std::vector<PackEntry>& existingOrder);

    void setActivePacks(const std::vector<PackEntry>& packs);
    void clearCache();

    // Direct in-memory read from active .zip packs (highest priority first)
    std::optional<VirtualAsset> readJavaAsset(const std::string& javaRelativePath);
    bool hasJavaAsset(const std::string& javaRelativePath) const;

    const std::string& packsDirectory() const noexcept { return mPacksDir; }

private:
    struct IndexedZipPack {
        std::string fileName;
        std::string fullPath;
        bool isDirectory = false;
        std::unordered_map<std::string, uint64_t> entryOffsets;
    };

    std::optional<std::vector<uint8_t>> extractFromZip(const std::string& zipPath, const std::string& internalPath) const;

    mutable std::shared_mutex mMutex;
    std::string mPacksDir;
    size_t mMaxCacheBytes;
    size_t mCurrentCacheBytes = 0;
    std::vector<IndexedZipPack> mActivePacks;
    std::unordered_map<std::string, VirtualAsset> mAssetCache;
};

} // namespace javapack::vfs
