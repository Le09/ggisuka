#include <windows.h>
#include <string.h>

#include "log.h"
#include "patch.h"

int patch_bytes(uintptr_t addr, const void *bytes, unsigned len, const void *expect)
{
    void *p = (void *)addr;
    if (expect && memcmp(p, expect, len) != 0) {
        log_msg("patch: unexpected bytes at %08lx, skipping", (unsigned long)addr);
        log_hex("  found", p, len);
        return 0;
    }
    DWORD old;
    if (!VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &old)) {
        log_msg("patch: VirtualProtect failed at %08lx (%lu)", (unsigned long)addr, GetLastError());
        return 0;
    }
    memcpy(p, bytes, len);
    VirtualProtect(p, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, len);
    return 1;
}

int patch_call(uintptr_t addr, void *target, uintptr_t *orig_out)
{
    const unsigned char *p = (const unsigned char *)addr;
    if (p[0] != 0xE8) {
        log_msg("patch_call: no E8 call at %08lx", (unsigned long)addr);
        return 0;
    }
    int32_t old_rel;
    memcpy(&old_rel, p + 1, 4);
    if (orig_out)
        *orig_out = addr + 5 + (uintptr_t)old_rel;

    unsigned char code[5] = {0xE8};
    int32_t rel = (int32_t)((uintptr_t)target - (addr + 5));
    memcpy(code + 1, &rel, 4);
    return patch_bytes(addr, code, 5, NULL);
}

int patch_jmp(uintptr_t addr, void *target, unsigned len)
{
    unsigned char code[32];
    if (len < 5 || len > sizeof code)
        return 0;
    memset(code, 0x90, len);
    code[0] = 0xE9;
    int32_t rel = (int32_t)((uintptr_t)target - (addr + 5));
    memcpy(code + 1, &rel, 4);
    return patch_bytes(addr, code, len, NULL);
}
