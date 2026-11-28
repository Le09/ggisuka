#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "log.h"
#include "probe.h"

typedef struct {
    int valid;
    uint8_t facing, facing_alt;
    uint32_t flags;
    uint16_t action;
    uint32_t raw_held, gp_held;
    uint32_t cfg[6];
    uint8_t ext_9c;
    uint16_t ext_86;
} snap_t;

static snap_t g_prev[4];
static unsigned g_frame;
void probe_pools(int dump_all);
static int g_mark_down;

static int readable(const void *p, unsigned len)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof mbi))
        return 0;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return 0;
    return (uintptr_t)p + len <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
}

static int take(int i, snap_t *s)
{
    memset(s, 0, sizeof *s);
    const uint8_t *base = *(uint8_t *const *)GGDX_PLAYER_BASE_PTR;
    if (!base || !((const uint8_t *)GGDX_PLAYER_ACTIVE)[i])
        return 0;
    const uint8_t *pl = base + i * GGDX_PLAYER_STRIDE;
    if (!readable(pl, GGDX_PLAYER_STRIDE))
        return 0;
    s->facing = pl[PL_OFF_FACING];
    s->facing_alt = pl[PL_OFF_FACING_ALT];
    memcpy(&s->flags, pl + PL_OFF_FLAGS, 4);
    memcpy(&s->action, pl + PL_OFF_ACTION, 2);
    uint8_t pad = pl[PL_OFF_PAD_INDEX];
    int32_t slot;
    memcpy(&slot, pl + PL_OFF_SLOT, 4);
    if (pad < 4)
        s->raw_held = RAW_PAD[pad].held & 0xFFFF;
    if (slot >= 0 && slot < 4)
        s->gp_held = GP_PAD[slot].held & 0xFFFF;
    const uint8_t *ext = *(const uint8_t *const *)(pl + PL_OFF_EXT);
    if (readable(ext, 0x100)) {
        memcpy(s->cfg, ext + EXT_OFF_BTN0, sizeof s->cfg);
        s->ext_9c = ext[0x9C];
        memcpy(&s->ext_86, ext + 0x86, 2);
    }
    s->valid = 1;
    return 1;
}

void probe_frame(void)
{
    g_frame++;

    int mark = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
    int marked = mark && !g_mark_down;
    if (marked)
        log_msg("---- MARK (F9) frame %u ----", g_frame);
    g_mark_down = mark;
    probe_pools(marked);

    for (int i = 0; i < 4; i++) {
        snap_t s;
        take(i, &s);
        snap_t *p = &g_prev[i];
        if (s.valid && (!p->valid || memcmp(p->cfg, s.cfg, sizeof s.cfg)))
            log_msg("f%u P%d keycfg P=%04x K=%04x S=%04x H=%04x B4=%04x B5=%04x", g_frame, i,
                    s.cfg[0], s.cfg[1], s.cfg[2], s.cfg[3], s.cfg[4], s.cfg[5]);
        if (s.valid != p->valid || s.facing != p->facing || s.facing_alt != p->facing_alt ||
            s.flags != p->flags || s.action != p->action || s.raw_held != p->raw_held ||
            s.gp_held != p->gp_held || s.ext_9c != p->ext_9c || s.ext_86 != p->ext_86) {
            if (s.valid)
                log_msg("f%u P%d face=%u/%u flags=%08x act=%04x raw=%04x gp=%04x e9c=%02x e86=%04x",
                        g_frame, i, s.facing, s.facing_alt, s.flags, s.action, s.raw_held,
                        s.gp_held, s.ext_9c, s.ext_86);
            else if (p->valid)
                log_msg("f%u P%d gone", g_frame, i);
        }
        *p = s;
    }
}

/* ---- Object pool watcher (finding the FD barrier effect) ---- */

typedef struct {
    uint32_t ptr_addr;
    int n;
    char tag;
} pool_t;

static const pool_t g_pools[] = {
    {GGDX_POOL_MAIN_PTR, GGDX_POOL_MAIN_N, 'M'},
    {GGDX_POOL_B_PTR, GGDX_POOL_B_N, 'B'},
    {GGDX_POOL_FX_PTR, GGDX_POOL_FX_N, 'E'},
};

/* Signature per object: first 0x14 bytes (id, facing, flags, pending, ..., action). */
static uint8_t g_sig[3][GGDX_POOL_FX_N][0x14];

static int obj_live(const uint8_t *sig)
{
    for (int k = 0; k < 0x14; k++)
        if (sig[k])
            return 1;
    return 0;
}

void probe_pools(int dump_all)
{
    for (int p = 0; p < 3; p++) {
        const uint8_t *base = *(const uint8_t *const *)g_pools[p].ptr_addr;
        if (!base || !readable(base, g_pools[p].n * GGDX_PLAYER_STRIDE))
            continue;
        for (int i = 0; i < g_pools[p].n; i++) {
            const uint8_t *o = base + i * GGDX_PLAYER_STRIDE;
            uint8_t *prev = g_sig[p][i];
            int was = obj_live(prev), is = obj_live(o);
            uint16_t id, act;
            memcpy(&id, o, 2);
            memcpy(&act, o + PL_OFF_ACTION, 2);
            if (is && (!was || memcmp(prev, o, 2) || memcmp(prev + PL_OFF_ACTION, o + PL_OFF_ACTION, 2)))
                log_msg("f%u obj %c%d %s id=%04x act=%04x", g_frame, g_pools[p].tag, i,
                        was ? "chg" : "NEW", id, act);
            else if (!is && was)
                log_msg("f%u obj %c%d gone", g_frame, g_pools[p].tag, i);
            if (is && dump_all && p > 0) {
                char label[32];
                snprintf(label, sizeof label, "dump %c%d", g_pools[p].tag, i);
                log_hex(label, o, GGDX_PLAYER_STRIDE);
            }
            memcpy(prev, o, 0x14);
        }
    }
}
