#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <dlfcn.h>
#include <mutex>

#define LOG_TAG "JavaPackLoader"

namespace javapack {

namespace {
std::atomic<uint64_t> gFaultCount{0};
std::mutex gFaultMutex;
std::string gLastFault;
} // namespace

bool CrashGuard::isExecutableAddress(uintptr_t addr) noexcept {
    if (addr == 0) return false;
    Dl_info info{};
    if (dladdr(reinterpret_cast<const void*>(addr), &info) == 0) {
        return false;
    }
    return info.dli_fbase != nullptr;
}

bool CrashGuard::isReadableRange(uintptr_t addr, size_t bytes) noexcept {
    if (addr == 0 || bytes == 0) return false;
    return isExecutableAddress(addr);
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
