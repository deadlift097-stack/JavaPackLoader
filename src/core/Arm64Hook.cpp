#include "core/Arm64Hook.hpp"
#include "javapack/CrashGuard.hpp"

#include <android/log.h>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

#define LOG_TAG "JavaPackLoader"

namespace javapack::hook {

namespace {

bool isPcRelativeInsn(uint32_t insn) noexcept {
    // Reject B / BL (0x14000000 / 0x94000000), B.cond (0x54000000), CBZ/CBNZ (0x34000000),
    // TBZ/TBNZ (0x36000000), ADR/ADRP (0x10000000), LDR literal (0x18000000 / 0x58000000)
    if ((insn & 0x7C000000u) == 0x14000000u) return true; // B / BL
    if ((insn & 0xFF000010u) == 0x54000000u) return true; // B.cond
    if ((insn & 0x7E000000u) == 0x34000000u) return true; // CBZ / CBNZ
    if ((insn & 0x7E000000u) == 0x36000000u) return true; // TBZ / TBNZ
    if ((insn & 0x1F000000u) == 0x10000000u) return true; // ADR / ADRP
    if ((insn & 0xBF000000u) == 0x18000000u) return true; // LDR literal
    return false;
}

void writeJumpStub(uint8_t* dst, uintptr_t target) noexcept {
    // ldr x16, #8 ; br x16 ; .quad target
    const uint32_t ldrX16 = 0x58000050u;
    const uint32_t brX16 = 0xD61F0200u;
    std::memcpy(dst + 0, &ldrX16, 4);
    std::memcpy(dst + 4, &brX16, 4);
    std::memcpy(dst + 8, &target, 8);
}

} // namespace

bool Arm64Hook::install(uintptr_t targetAddr, void* detourFn, void** outOriginalTrampoline) noexcept {
#if !defined(__aarch64__)
    (void)targetAddr;
    (void)detourFn;
    (void)outOriginalTrampoline;
    return false;
#else
    if (!CrashGuard::isExecutableAddress(targetAddr) || !detourFn || !outOriginalTrampoline) {
        return false;
    }

    const uint32_t* insns = reinterpret_cast<const uint32_t*>(targetAddr);
    for (int i = 0; i < 4; ++i) {
        if (isPcRelativeInsn(insns[i])) {
            __android_log_print(
                ANDROID_LOG_WARN,
                LOG_TAG,
                "[Arm64Hook] Skipping 0x%lx: PC-relative instruction in prologue[%d] = 0x%08x",
                static_cast<unsigned long>(targetAddr),
                i,
                insns[i]
            );
            return false;
        }
    }

    void* trampoline = mmap(nullptr, 64, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (trampoline == MAP_FAILED) {
        return false;
    }

    auto* trampBytes = static_cast<uint8_t*>(trampoline);
    std::memcpy(trampBytes, reinterpret_cast<const void*>(targetAddr), 16);
    writeJumpStub(trampBytes + 16, targetAddr + 16);
    __builtin___clear_cache(reinterpret_cast<char*>(trampBytes), reinterpret_cast<char*>(trampBytes + 32));

    const long pageSize = sysconf(_SC_PAGESIZE);
    const uintptr_t pageStart = targetAddr & ~static_cast<uintptr_t>(pageSize - 1);
    const size_t protectLen = ((targetAddr + 16) > (pageStart + pageSize)) ? static_cast<size_t>(pageSize * 2) : static_cast<size_t>(pageSize);

    if (mprotect(reinterpret_cast<void*>(pageStart), protectLen, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        munmap(trampoline, 64);
        return false;
    }

    writeJumpStub(reinterpret_cast<uint8_t*>(targetAddr), reinterpret_cast<uintptr_t>(detourFn));
    __builtin___clear_cache(reinterpret_cast<char*>(targetAddr), reinterpret_cast<char*>(targetAddr + 16));
    mprotect(reinterpret_cast<void*>(pageStart), protectLen, PROT_READ | PROT_EXEC);

    *outOriginalTrampoline = trampoline;
    return true;
#endif
}

} // namespace javapack::hook
