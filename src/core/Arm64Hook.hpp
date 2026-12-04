#pragma once

#include <cstdint>

namespace javapack::hook {

class Arm64Hook {
public:
    // Installs a 16-byte AArch64 trampoline hook safely.
    // Returns false without modifying memory if the prologue contains PC-relative instructions.
    static bool install(uintptr_t targetAddr, void* detourFn, void** outOriginalTrampoline) noexcept;
};

} // namespace javapack::hook
