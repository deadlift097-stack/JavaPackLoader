#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <dlfcn.h>
#include <mutex>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

#define LOG_TAG "JavaPackLoader"

namespace javapack {

namespace {
std::atomic<uint64_t> gFaultCount{0};
std::mutex gFaultMutex;
std::string gLastFault;
} // namespace

bool CrashGuard::isExecutableAddress(uintptr_t addr) noexcept {
    if (addr == 0) return false;
    if (!isReadableRange(addr, 16)) return false;
    Dl_info info{};
    if (dladdr(reinterpret_cast<const void*>(addr), &info) == 0) {
        return false;
    }
    return info.dli_fbase != nullptr;
}

bool CrashGuard::isReadableRange(uintptr_t addr, size_t bytes) noexcept {
    if (addr == 0 || bytes == 0) return false;
    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) return false;

    const uintptr_t startPage = addr & ~static_cast<uintptr_t>(pageSize - 1);
    const uintptr_t endAddr = addr + bytes;
    if (endAddr < addr) return false; // overflow

    const size_t totalLen = ((endAddr - startPage) + static_cast<size_t>(pageSize) - 1) & ~static_cast<size_t>(pageSize - 1);
    const size_t numPages = totalLen / static_cast<size_t>(pageSize);
    if (numPages == 0 || numPages > 64) return false;

    unsigned char vec[64]{};
    if (mincore(reinterpret_cast<void*>(startPage), totalLen, vec) != 0) {
        return false;
    }
    return true;
}

void CrashGuard::recordFault(const char* stage, const char* reason) noexcept {
    gFaultCount.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(gFaultMutex);
    gLastFault = std::string(stage ? stage : "unknown") + ": " + (reason ? reason : "error");
    __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "[CrashGuard] %s", gLastFault.c_str());
}

uint64_t CrashGuard::faultCount() noexcept {
    return gFaultCount.load(std::memory_order_relaxed);
}

std::string CrashGuard::lastFault() noexcept {
    std::lock_guard<std::mutex> lock(gFaultMutex);
    return gLastFault;
}

} // namespace javapack
