#pragma once
#include <stdint.h>

/* All helpers temporarily lift page protection and flush the icache.
 * They return 1 on success, 0 on failure (and log the reason). */

/* Overwrite `len` bytes at `addr`. If `expect` is non-NULL, the current bytes
 * must match it first. That guards against patching the wrong code. */
int patch_bytes(uintptr_t addr, const void *bytes, unsigned len, const void *expect);

/* Retarget an existing `call rel32` (E8 xx xx xx xx) at `addr` to `target`.
 * If `orig_out` is non-NULL, it receives the original callee address. */
int patch_call(uintptr_t addr, void *target, uintptr_t *orig_out);

/* Write `jmp rel32` to `target` at `addr`, NOP-filling up to `len` bytes
 * (len >= 5). The caller is responsible for the trampoline / jumping back. */
int patch_jmp(uintptr_t addr, void *target, unsigned len);
