#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>

namespace javapack {

class CrashGuard {
public:
    static bool isExecutableAddress(uintptr_t addr) noexcept;
    static bool isReadableRange(uintptr_t addr, size_t bytes) noexcept;

    template <typename Fn>
    static bool runSafe(const char* stage, Fn&& fn) noexcept {
        try {
            fn();
            return true;
        } catch (const std::exception& e) {
            recordFault(stage, e.what());
            return false;
        } catch (...) {
            recordFault(stage, "unknown exception");
            return false;
        }
    }

    static void recordFault(const char* stage, const char* reason) noexcept;
    static uint64_t faultCount() noexcept;
    static std::string lastFault() noexcept;
};

} // namespace javapack
