#include "vfs/JavaPackVFS.hpp"
#include "javapack/CrashGuard.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <zlib.h>

namespace fs = std::filesystem;

namespace javapack::vfs {

namespace {

uint16_t readU16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readU32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

// Lightweight ZIP central-directory parser (zero external .mcpack conversion)
std::vector<std::string> listZipEntries(const std::string& zipPath) {
    std::vector<std::string> names;
    std::ifstream ifs(zipPath, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return names;
    auto fileSize = static_cast<size_t>(ifs.tellg());
    if (fileSize < 22) return names;

    size_t searchLen = std::min<size_t>(fileSize, 65557);
    std::vector<uint8_t> tail(searchLen);
    ifs.seekg(static_cast<std::streamoff>(fileSize - searchLen));
    ifs.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(searchLen));

    size_t eocdOffset = searchLen;
    for (size_t i = searchLen - 22; ; --i) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            eocdOffset = i;
            break;
        }
        if (i == 0) return names;
    }

    uint16_t totalEntries = readU16(&tail[eocdOffset + 10]);
    uint32_t cdSize = readU32(&tail[eocdOffset + 12]);
    uint32_t cdOffset = readU32(&tail[eocdOffset + 16]);
    if (cdSize > 32 * 1024 * 1024 || cdOffset + cdSize > fileSize) return names;

    std::vector<uint8_t> cd(cdSize);
    ifs.seekg(cdOffset);
    ifs.read(reinterpret_cast<char*>(cd.data()), cdSize);

    size_t pos = 0;
    for (uint16_t idx = 0; idx < totalEntries && pos + 46 <= cdSize; ++idx) {
        if (readU32(&cd[pos]) != 0x02014b50) break;
        uint16_t nameLen = readU16(&cd[pos + 28]);
        uint16_t extraLen = readU16(&cd[pos + 30]);
        uint16_t commentLen = readU16(&cd[pos + 32]);
        if (pos + 46 + nameLen > cdSize) break;
        names.emplace_back(reinterpret_cast<const char*>(&cd[pos + 46]), nameLen);
        pos += 46 + nameLen + extraLen + commentLen;
    }
    return names;
}

} // namespace

JavaPackVFS::JavaPackVFS(size_t maxCacheBytes) : mMaxCacheBytes(maxCacheBytes) {}

std::string JavaPackVFS::ensurePacksDirectory(const std::string& preferredBaseDir) {
    std::unique_lock lock(mMutex);
    std::vector<std::string> candidates;
    if (!preferredBaseDir.empty()) {
        candidates.push_back(preferredBaseDir + "/java_resource_packs");
    }
    // Exact LeviLauncher com.mojang directory
    const std::string leviComMojang = "/storage/emulated/0/Android/media/org.levimc.launcher/minecraft/_shared/internal/games/com.mojang";
    candidates.push_back(leviComMojang + "/java_resource_packs");
    candidates.push_back(leviComMojang + "/java resource pack");
    candidates.push_back("/storage/emulated/0/games/com.mojang/java_resource_packs");
    candidates.push_back("/sdcard/games/com.mojang/java_resource_packs");

    // Prefer an existing non-empty folder first, otherwise create java_resource_packs in LeviLauncher com.mojang
    for (const auto& dir : candidates) {
        std::error_code ec;
        if (fs::exists(dir, ec) && fs::is_directory(dir, ec)) {
            mPacksDir = dir;
            return mPacksDir;
        }
    }
    for (const auto& dir : candidates) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (!ec && fs::exists(dir, ec)) {
            mPacksDir = dir;
            return mPacksDir;
        }
    }
    mPacksDir = candidates.front();
    return mPacksDir;
}

std::vector<PackEntry> JavaPackVFS::scanPacks(const std::string& packsDir, const std::vector<PackEntry>& existingOrder) {
    std::vector<PackEntry> result;
    std::error_code ec;
    if (!fs::exists(packsDir, ec)) return result;

    std::unordered_map<std::string, PackEntry> prior;
    for (const auto& e : existingOrder) prior[e.fileName] = e;

    for (const auto& entry : fs::directory_iterator(packsDir, ec)) {
        if (ec) break;
        const auto name = entry.path().filename().string();
        bool isZip = entry.is_regular_file(ec) && entry.path().extension() == ".zip";
        bool isDir = entry.is_directory(ec);
        if (!isZip && !isDir) continue;

        PackEntry item;
        item.fileName = name;
        item.displayName = isZip ? entry.path().stem().string() : name;
        if (auto it = prior.find(name); it != prior.end()) {
            item.enabled = it->second.enabled;
            item.priority = it->second.priority;
        }

        // Parse pack.mcmeta directly without converting .zip -> .mcpack
        std::optional<std::vector<uint8_t>> mcmeta;
        if (isZip) {
            mcmeta = extractFromZip(entry.path().string(), "pack.mcmeta");
        } else {
            auto p = entry.path() / "pack.mcmeta";
            if (fs::exists(p, ec)) {
                std::ifstream ifs(p, std::ios::binary);
                mcmeta = std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), {});
            }
        }
        if (mcmeta && !mcmeta->empty()) {
            auto j = nlohmann::json::parse(mcmeta->begin(), mcmeta->end(), nullptr, false);
            if (!j.is_discarded() && j.contains("pack") && j["pack"].is_object()) {
                item.packFormat = j["pack"].value("pack_format", 0);
                if (j["pack"].contains("description") && j["pack"]["description"].is_string()) {
                    item.description = j["pack"]["description"].get<std::string>();
                }
            }
        }
        result.push_back(std::move(item));
    }

    std::sort(result.begin(), result.end(), [](const PackEntry& a, const PackEntry& b) {
        return a.priority > b.priority;
    });
    return result;
}

void JavaPackVFS::setActivePacks(const std::vector<PackEntry>& packs) {
    std::unique_lock lock(mMutex);
    mActivePacks.clear();
    mAssetCache.clear();
    mCurrentCacheBytes = 0;

    std::vector<PackEntry> sorted = packs;
    std::sort(sorted.begin(), sorted.end(), [](const PackEntry& a, const PackEntry& b) {
        return a.priority > b.priority;
    });

    for (const auto& p : sorted) {
        if (!p.enabled) continue;
        fs::path full = fs::path(mPacksDir) / p.fileName;
        std::error_code ec;
        if (!fs::exists(full, ec)) continue;

        IndexedZipPack idx;
        idx.fileName = p.fileName;
        idx.fullPath = full.string();
        idx.isDirectory = fs::is_directory(full, ec);
        if (!idx.isDirectory) {
            for (const auto& entryName : listZipEntries(idx.fullPath)) {
                idx.entryOffsets[entryName] = 1;
            }
        }
        mActivePacks.push_back(std::move(idx));
    }
}

void JavaPackVFS::clearCache() {
    std::unique_lock lock(mMutex);
    mAssetCache.clear();
    mCurrentCacheBytes = 0;
}

bool JavaPackVFS::hasJavaAsset(const std::string& javaRelativePath) const {
    std::shared_lock lock(mMutex);
    for (const auto& pack : mActivePacks) {
        if (pack.isDirectory) {
            std::error_code ec;
            if (fs::exists(fs::path(pack.fullPath) / javaRelativePath, ec)) return true;
        } else if (pack.entryOffsets.contains(javaRelativePath)) {
            return true;
        }
    }
    return false;
}

std::optional<VirtualAsset> JavaPackVFS::readJavaAsset(const std::string& javaRelativePath) {
    {
        std::shared_lock lock(mMutex);
        if (auto it = mAssetCache.find(javaRelativePath); it != mAssetCache.end()) {
            return it->second;
        }
    }

    std::unique_lock lock(mMutex);
    if (auto it = mAssetCache.find(javaRelativePath); it != mAssetCache.end()) {
        return it->second;
    }

    for (const auto& pack : mActivePacks) {
        std::optional<std::vector<uint8_t>> data;
        if (pack.isDirectory) {
            std::error_code ec;
            fs::path p = fs::path(pack.fullPath) / javaRelativePath;
            if (fs::is_regular_file(p, ec)) {
                std::ifstream ifs(p, std::ios::binary);
                data = std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), {});
            }
        } else if (pack.entryOffsets.contains(javaRelativePath)) {
            data = extractFromZip(pack.fullPath, javaRelativePath);
        }

        if (data && !data->empty()) {
            VirtualAsset asset{pack.fileName, javaRelativePath, std::move(*data)};
            if (mCurrentCacheBytes + asset.bytes.size() <= mMaxCacheBytes) {
                mCurrentCacheBytes += asset.bytes.size();
                mAssetCache.emplace(javaRelativePath, asset);
            }
            return asset;
        }
    }
    return std::nullopt;
}

std::optional<std::vector<uint8_t>> JavaPackVFS::extractFromZip(const std::string& zipPath, const std::string& internalPath) const {
    std::optional<std::vector<uint8_t>> out;
    CrashGuard::runSafe("JavaPackVFS::extractFromZip", [&]() {
        std::ifstream ifs(zipPath, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) return;
        auto fileSize = static_cast<size_t>(ifs.tellg());
        if (fileSize < 22) return;

        size_t searchLen = std::min<size_t>(fileSize, 65557);
        std::vector<uint8_t> tail(searchLen);
        ifs.seekg(static_cast<std::streamoff>(fileSize - searchLen));
        ifs.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(searchLen));

        size_t eocdOffset = searchLen;
        for (size_t i = searchLen - 22; ; --i) {
            if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
                eocdOffset = i;
                break;
            }
            if (i == 0) return;
        }

        uint16_t totalEntries = readU16(&tail[eocdOffset + 10]);
        uint32_t cdSize = readU32(&tail[eocdOffset + 12]);
        uint32_t cdOffset = readU32(&tail[eocdOffset + 16]);
        if (cdSize > 32 * 1024 * 1024 || cdOffset + cdSize > fileSize) return;

        std::vector<uint8_t> cd(cdSize);
        ifs.seekg(cdOffset);
        ifs.read(reinterpret_cast<char*>(cd.data()), cdSize);

        size_t pos = 0;
        for (uint16_t idx = 0; idx < totalEntries && pos + 46 <= cdSize; ++idx) {
            if (readU32(&cd[pos]) != 0x02014b50) break;
            uint16_t method = readU16(&cd[pos + 10]);
            uint32_t compSize = readU32(&cd[pos + 20]);
            uint32_t uncompSize = readU32(&cd[pos + 24]);
            uint16_t nameLen = readU16(&cd[pos + 28]);
            uint16_t extraLen = readU16(&cd[pos + 30]);
            uint16_t commentLen = readU16(&cd[pos + 32]);
            uint32_t localHeaderOffset = readU32(&cd[pos + 42]);

            std::string entryName(reinterpret_cast<const char*>(&cd[pos + 46]), nameLen);
            pos += 46 + nameLen + extraLen + commentLen;
            if (entryName != internalPath) continue;
            if (compSize > 64 * 1024 * 1024 || uncompSize > 64 * 1024 * 1024 || localHeaderOffset + 30 > fileSize) return;

            uint8_t lfh[30]{};
            ifs.seekg(localHeaderOffset);
            ifs.read(reinterpret_cast<char*>(lfh), 30);
            if (readU32(lfh) != 0x04034b50) return;

            uint16_t lNameLen = readU16(&lfh[26]);
            uint16_t lExtraLen = readU16(&lfh[28]);
            size_t dataOffset = static_cast<size_t>(localHeaderOffset) + 30 + lNameLen + lExtraLen;
            if (dataOffset + compSize > fileSize) return;

            std::vector<uint8_t> compressed(compSize);
            ifs.seekg(static_cast<std::streamoff>(dataOffset));
            ifs.read(reinterpret_cast<char*>(compressed.data()), compSize);

            if (method == 0) {
                out = std::move(compressed);
                return;
            }
            if (method == 8) {
                std::vector<uint8_t> raw(uncompSize);
                z_stream zs{};
                zs.next_in = compressed.data();
                zs.avail_in = compSize;
                zs.next_out = raw.data();
                zs.avail_out = uncompSize;
                if (inflateInit2(&zs, -MAX_WBITS) == Z_OK) {
                    int rc = inflate(&zs, Z_FINISH);
                    inflateEnd(&zs);
                    if (rc == Z_STREAM_END) {
                        out = std::move(raw);
                    }
                }
            }
            return;
        }
    });
    return out;
}

} // namespace javapack::vfs
