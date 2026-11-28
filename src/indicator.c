/* S6: guard indicator, built on the FD barrier effect (object id 0x73).
 *
 * Real FD barrier: recoloured green (immediates patched in its draw code).
 * Guard indicator: the same barrier, spawned by us, drawn in a softer purple.
 *
 * The barrier's per-frame handler (table 0x5D1E98, id 0x73 action 0) is
 * replaced by barrier_tick(). The original keeps the barrier on its owner and
 * ends it once owner+0x22 bit 0x08 ("FD buttons held") clears. For a guard
 * indicator we set that bit only around the original call, so gameplay never
 * sees it. */
#include <windows.h>
#include <string.h>

#include "controls.h"
#include "game.h"
#include "indicator.h"
#include "log.h"
#include "patch.h"

void *game_spawn(uint32_t id, void *owner, const void *params); /* thunks.S */
void guard_draw(void *obj);                                     /* thunks.S */

/* Guard ring colours, ARGB: outer, outer edge, inner, inner edge.
 * The FD originals at alpha 0x80 instead of 0xE0 (less strong). */
uint32_t g_guard_col[4] = {0x80FF60FFu, 0x00FF80FFu, 0x806060FFu, 0x000080FFu};

typedef void(__cdecl *tick_fn)(uint8_t *obj);
static tick_fn g_orig_tick;
static int g_installed;

static int player_index(const uint8_t *owner)
{
    const uint8_t *base = *(const uint8_t *const *)GGDX_PLAYER_BASE_PTR;
    if (!base || owner < base || owner >= base + 4 * GGDX_PLAYER_STRIDE)
        return -1;
    if ((owner - base) % GGDX_PLAYER_STRIDE)
        return -1;
    return (int)((owner - base) / GGDX_PLAYER_STRIDE);
}

/* S6 "active": Guard held and in a state where guarding makes sense. */
static int guard_active(const uint8_t *pl, int idx)
{
    if (!controls_guard_held(idx))
        return 0;
    uint16_t act;
    memcpy(&act, pl + PL_OFF_ACTION, 2);
    return act == ACT_NEUTRAL || act == ACT_WALK_BACK || act == ACT_FD;
}

static void __cdecl barrier_tick(uint8_t *obj)
{
    uint8_t *owner = *(uint8_t **)(obj + FX_OFF_OWNER);
    int idx = player_index(owner);
    int fd = owner && (owner[PL_OFF_FLAGS22] & PL_F22_FD_BUTTONS);

    if (idx < 0 || fd) {
        g_orig_tick(obj); /* real FD (or not a player's): original behaviour, green */
        return;
    }
    if (guard_active(owner, idx)) {
        owner[PL_OFF_FLAGS22] |= PL_F22_FD_BUTTONS;
        g_orig_tick(obj);
        owner[PL_OFF_FLAGS22] &= (uint8_t)~PL_F22_FD_BUTTONS;
        *(void **)(obj + FX_OFF_DRAW) = (void *)guard_draw;
        return;
    }
    if (*(void **)(obj + FX_OFF_DRAW) == (void *)guard_draw) {
        /* Our guard barrier, guard ended: remove at once, no (green) fade-out. */
        *(uint32_t *)(obj + PL_OFF_FLAGS) |= OBJ_FLAG_KILL;
        return;
    }
    g_orig_tick(obj); /* real FD barrier ending: original fade-out */
}

void indicator_frame(void)
{
    if (!g_installed)
        return;
    uint8_t *base = *(uint8_t **)GGDX_PLAYER_BASE_PTR;
    if (!base)
        return;
    for (int i = 0; i < 4; i++) {
        if (!((const uint8_t *)GGDX_PLAYER_ACTIVE)[i])
            continue;
        uint8_t *pl = base + i * GGDX_PLAYER_STRIDE;
        if (!guard_active(pl, i))
            continue;
        /* Spawn flag 0x08: at most one barrier per owner, so this is a no-op
         * while one exists (ours or the real FD one). */
        uint32_t params[7] = {FX_SPAWN_UNIQUE};
        game_spawn(FX_ID_FD_BARRIER, pl, params);
    }
}

static int patch_imm32(uintptr_t insn, uint8_t opcode, uint32_t from, uint32_t to)
{
    uint8_t expect[5] = {opcode}, code[5] = {opcode};
    memcpy(expect + 1, &from, 4);
    memcpy(code + 1, &to, 4);
    return patch_bytes(insn, code, 5, expect);
}

void indicator_install(void)
{
    /* Real FD barrier -> green. push imm32 = 0x68, or eax,imm32 = 0x0D. */
    int ok = 1;
    ok &= patch_imm32(0x0045A88F, 0x68, 0x00FF80FFu, 0x0080FF80u); /* outer edge */
    ok &= patch_imm32(0x0045A894, 0x68, 0xE0FF60FFu, 0xE060FF60u); /* outer */
    ok &= patch_imm32(0x0045A8AB, 0x68, 0x000080FFu, 0x0000FF80u); /* inner edge */
    ok &= patch_imm32(0x0045A8B0, 0x68, 0xE06060FFu, 0xE040FFA0u); /* inner */
    ok &= patch_imm32(0x0045A9B7, 0x0D, 0x009960FFu, 0x0060FF99u); /* fade-out */
    log_msg("FD barrier recolour: %s", ok ? "green" : "FAILED (partial)");

    uint32_t cur = *(const uint32_t *)FX_TICK_TABLE_FD_BARRIER;
    if (cur != FX_FN_FD_BARRIER_TICK) {
        log_msg("indicator: unexpected barrier handler %08x, not installed", cur);
        return;
    }
    g_orig_tick = (tick_fn)cur;
    uint32_t mine = (uint32_t)(uintptr_t)barrier_tick;
    if (patch_bytes(FX_TICK_TABLE_FD_BARRIER, &mine, 4, &cur)) {
        g_installed = 1;
        log_msg("indicator: guard barrier installed");
    }
}
