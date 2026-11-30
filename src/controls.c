#include <windows.h>
#include <string.h>

#include "controls.h"
#include "game.h"
#include "log.h"
#include "patch.h"
#include "remap.h"

/* Per-controller state. Indexed by RAW_PAD index (player+0x1F). */
typedef struct {
    uint32_t prev_phys;  /* physical (unmodified) held bits, last frame */
    int back_frames;     /* consecutive frames of "back" held in a turnable state */
    int lane_wait;       /* 0 idle, 1..LANE_WAIT_FRAMES waiting for a 2nd button, >W done */
    uint32_t lane_atk;   /* attack bit that started the wait */
    int fd_lock;         /* FD done: attack buttons stay off until all released */
} ctl_t;

static ctl_t g_ctl[4];
static int g_enabled = 1;
static int g_guard_held[4];
static int g_guard_walk_back[4]; /* Guard + back held this frame */
static int g_toggle_down;
static int g_boost_logged[4];
static int g_guard_k_back_attack = 1; /* [controls] guard_k: Guard + K = Back Attack (K+S) */

static int turnable(uint16_t act)
{
    return act == ACT_NEUTRAL || act == ACT_WALK_FWD || act == ACT_WALK_BACK;
}

static void update_player(int i, uint8_t *pl)
{
    uint8_t pad = pl[PL_OFF_PAD_INDEX];
    if (pad >= 4)
        return;
    uint8_t *ext = player_ext(pl);
    if (!ext || ext[EXT_OFF_IS_CPU])
        return;

    uint32_t turn_mask, atk_mask = 0, btn[4]; /* P K S H, as KEY CONFIG assigns them */
    memcpy(&turn_mask, ext + EXT_OFF_TURN, 4);
    memcpy(btn, ext + EXT_OFF_BTN0, sizeof btn);
    for (int b = 0; b < 4; b++)
        atk_mask |= btn[b];
    atk_mask &= ~turn_mask;
    if (!turn_mask)
        return;

    volatile pad_state_t *ps = &RAW_PAD[pad];
    ctl_t *c = &g_ctl[pad];
    uint32_t phys = ps->held;
    uint32_t atk_press = phys & atk_mask & ~c->prev_phys;
    int guard = (phys & turn_mask) != 0;
    g_guard_held[i] = guard;

    uint16_t act;
    memcpy(&act, pl + PL_OFF_ACTION, 2);
    uint32_t back = pl[PL_OFF_FACING] ? PAD_LEFT : PAD_RIGHT;
    uint32_t dirs = phys & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT);

    /* S3: TURN becomes Guard, so it never reaches the game as TURN... */
    uint32_t out = phys & ~turn_mask;

    /* ...except Guard + attack buttons:
     *   two attack buttons  -> FD: send back + P+K, whichever two were pressed.
     *                          The game's FD wants two of P/K/H or P+S (0x4813A0),
     *                          so K+S or S+H would walk back or Dust instead.
     *   one attack button   -> lane move: TURN + that button, as in the original;
     *                          K (no native T+K move) -> Back Attack: K+S, no TURN.
     * Both start with one button, so a single press is held back for up to
     * LANE_WAIT_FRAMES waiting for a second one. */
    uint32_t atk_held = phys & atk_mask;
    int n_atk = __builtin_popcount(atk_held);
    if (!guard) {
        c->lane_wait = 0;
    } else if (n_atk >= 2) {
        int16_t tension;
        memcpy(&tension, ext + EXT_OFF_TENSION, 2);
        out &= ~(PAD_LEFT | PAD_RIGHT | atk_mask);
        if (tension >= 1 && !ext[EXT_OFF_NO_TENSION]) /* as 0x461820: FD needs >= 1 */
            out |= back | btn[0] | btn[1];
        /* else: no FD possible, just Guard (no back: that would walk) */
        c->lane_wait = LANE_WAIT_FRAMES + 1; /* consumed: no lane move */
        c->fd_lock = 1;
    } else if (c->lane_wait == 0 && atk_press) {
        c->lane_wait = 1;
        c->lane_atk = atk_press;
        out &= ~atk_mask;
    } else if (c->lane_wait >= 1 && c->lane_wait <= LANE_WAIT_FRAMES) {
        if (c->lane_wait < LANE_WAIT_FRAMES && n_atk == 1) {
            c->lane_wait++;
            out &= ~atk_mask;
        } else {
            /* commit (also if already released) */
            if (g_guard_k_back_attack && btn[1] && c->lane_atk == (btn[1] & atk_mask)) {
                out |= btn[1] | btn[2];
                log_msg("ctl P%d back attack (Guard + K)", i);
            } else {
                out |= turn_mask | c->lane_atk;
                log_msg("ctl P%d lane move (atk %04x)", i, c->lane_atk);
            }
            c->lane_wait = LANE_WAIT_FRAMES + 1;
        }
    } else if (n_atk == 0) {
        c->lane_wait = 0;
    }
    /* After FD the game was sent P+K, not the buttons really held: letting go
     * of one would show the other as a fresh press (an attack). */
    if (c->fd_lock && !(guard && n_atk >= 2)) {
        if (n_atk == 0)
            c->fd_lock = 0;
        else
            out &= ~atk_mask;
    }

    /* Guard + forward does nothing (no walk). Forward still goes through with
     * an attack button, for the lane moves (6T+H = guard cancel line change). */
    uint32_t fwd = back == PAD_LEFT ? PAD_RIGHT : PAD_LEFT;
    if (guard && !(out & (atk_mask | turn_mask)))
        out &= ~fwd;
    g_guard_walk_back[i] = guard && (dirs & back) && !(dirs & (fwd | PAD_DOWN));

    /* S5, GG Boost: T + direction is the native quick dash, so Guard + a
     * direction sends a one-frame TURN press with that direction, when Guard
     * or a direction goes down. Back is facing-relative (keeps orientation).
     * (The 6th KEY CONFIG button, ext+0x50, is Jump in Boost: FUN_00489AF0.) */
    int boost = *(const int *)GGDX_SCENE == SCENE_BOOST;
    if (boost) {
        if (!g_boost_logged[i]) {
            g_boost_logged[i] = 1;
            uint32_t m[6];
            memcpy(m, ext + EXT_OFF_BTN0, sizeof m);
            log_msg("boost P%d masks P=%x K=%x S=%x H=%x T=%x jump=%x", i, m[0], m[1], m[2],
                    m[3], m[4], m[5]);
        }
        uint32_t lr = dirs & (PAD_LEFT | PAD_RIGHT);
        int guard_press = guard && !(c->prev_phys & turn_mask);
        int dir_press = (lr & ~c->prev_phys) != 0;
        if (guard && lr && (guard_press || dir_press) && n_atk == 0) {
            out |= turn_mask | lr; /* lr: forward was stripped above (Guard + forward) */
            log_msg("ctl P%d boost dash (%s)", i, lr == back ? "back" : "forward");
        }
    } else {
        g_boost_logged[i] = 0;
    }

    /* S1/S1b: holding back without Guard keeps the native walk-back (which
     * guards) for TURN_DELAY_FRAMES, then turns. Releasing inside the window
     * leaves the double-tap to the game, so backdash (S2) is untouched. */
    /* In Boost, T + direction is the dash: the injected TURN goes out with
     * no left/right on that frame, so it is a plain turn. */
    /* Boost turns at once: its dashes are Guard + direction, and the guard
     * window matters less against CPU enemies. The turn frame replaces the
     * first frame of back (no walk-back start, no stop in the middle). */
    int delay = boost ? 1 : TURN_DELAY_FRAMES;
    if (!guard && dirs == back && turnable(act)) {
        if (++c->back_frames == delay) {
            out |= turn_mask;
            if (boost)
                out &= ~(PAD_LEFT | PAD_RIGHT);
            log_msg("ctl P%d turn (act %02x%s)", i, act, boost ? ", boost" : "");
        }
    } else {
        c->back_frames = 0;
    }

    /* Rewrite this frame's pad, keeping the edge fields consistent. prev_held
     * already holds last frame's rewritten value (the pad update copies it). */
    uint32_t prev = ps->prev_held;
    ps->held = out;
    ps->pressed = out & ~prev;
    ps->released = prev & ~out;
    c->prev_phys = phys;
}

void controls_frame(void)
{
    /* F8 toggles the new controls (A/B testing, recording original behaviour). */
    int key = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    if (key && !g_toggle_down) {
        g_enabled = !g_enabled;
        memset(g_ctl, 0, sizeof g_ctl);
        log_msg("controls %s (F8)", g_enabled ? "ON" : "OFF");
    }
    g_toggle_down = key;
    memset(g_guard_held, 0, sizeof g_guard_held);
    memset(g_guard_walk_back, 0, sizeof g_guard_walk_back);
    if (!g_enabled)
        return;

    uint8_t *base = *(uint8_t **)GGDX_PLAYER_BASE_PTR;
    if (!base)
        return;
    for (int i = 0; i < 4; i++) {
        if (!((const uint8_t *)GGDX_PLAYER_ACTIVE)[i])
            continue;
        update_player(i, base + i * GGDX_PLAYER_STRIDE);
    }
}

int controls_guard_held(int idx)
{
    return idx >= 0 && idx < 4 && g_guard_held[idx];
}

/* Hit-time side check (S4). Isuka has no cross-ups (back blocks from every
 * side), so the mod adds one, only when a hit actually lands: in the game's
 * pending-hit resolution FUN_00458930, before it reads the guard bits. */
uint32_t g_hit_cont = GGDX_FN_HIT_RESOLVE + 5; /* thunks.S jumps back here */

static const uint8_t *hitter_of(const uint8_t *def)
{
    /* Same as FUN_00458930: def+0x60 (hitting object), else FUN_00446530's
     * fallback, the last attacker's player index at def+0x12E. */
    const uint8_t *h = *(const uint8_t *const *)(def + PL_OFF_HITTER);
    if (h)
        return mem_ok(h, 0x144) ? h : NULL;
    const uint8_t *base = *(const uint8_t *const *)GGDX_POOL_MAIN_PTR;
    uint8_t i = def[PL_OFF_ATTACKER_IDX];
    return base && i < GGDX_POOL_MAIN_N ? base + i * GGDX_PLAYER_STRIDE : NULL;
}

void __cdecl hit_guard_side(uint8_t *def)
{
    const uint8_t *base = *(const uint8_t *const *)GGDX_PLAYER_BASE_PTR;
    if (!g_enabled || !def || !base || def < base || def >= base + 4 * GGDX_PLAYER_STRIDE ||
        (def - base) % GGDX_PLAYER_STRIDE)
        return;
    int idx = (int)((def - base) / GGDX_PLAYER_STRIDE);
    if (!def[PL_OFF_HIT_PENDING] || !(def[PL_OFF_FLAGS22] & PL_F22_GUARD_ANY))
        return;
    const uint8_t *h = hitter_of(def);
    if (!h)
        return;
    int32_t my_x, x;
    memcpy(&my_x, def + OBJ_OFF_X, 4);
    memcpy(&x, h + OBJ_OFF_X, 4);
    int32_t d = x - my_x; /* > 0: hitter to my right */
    int behind = def[PL_OFF_FACING] ? d < 0 : d > 0;
    log_msg("hit P%d guard=%02x walkback=%d hitter=%p dx=%d behind=%d", idx,
            def[PL_OFF_FLAGS22] & 0x0F, g_guard_walk_back[idx], (const void *)h, d, behind);
    if (behind && g_guard_walk_back[idx])
        def[PL_OFF_FLAGS22] &= (uint8_t)~PL_F22_GUARD_ANY; /* hit from behind */
}

/* Guard decision hook (see _guard_dir_thunk): `v` is what FUN_0047F7E0
 * returned, facing-relative pad bits (0x8000 = back). Runs every frame.
 * Guard held -> guard (Isuka's back guard covers every side; walking back
 * with Guard is narrowed to the front at hit time, see hit_guard_side).
 * Down still selects crouch guard as usual. */
uint32_t __cdecl guard_back_bits(uint32_t v, const uint8_t *pl)
{
    const uint8_t *base = *(const uint8_t *const *)GGDX_PLAYER_BASE_PTR;
    if (!base || pl < base || pl >= base + 4 * GGDX_PLAYER_STRIDE ||
        (pl - base) % GGDX_PLAYER_STRIDE)
        return v;
    int idx = (int)((pl - base) / GGDX_PLAYER_STRIDE);
    if (!g_guard_held[idx])
        return v;
    return v | PAD_LEFT;
}

void guard_dir_thunk(void); /* thunks.S */
void hit_entry_thunk(void); /* thunks.S */

void controls_install(void)
{
    char path[MAX_PATH];
    ini_path(path, sizeof path);
    if (path[0])
        g_guard_k_back_attack = (int)GetPrivateProfileIntA("controls", "guard_k", 1, path);
    log_msg("controls: Guard + K = %s", g_guard_k_back_attack ? "Back Attack" : "T+K");

    /* 0x480009: E8 call 0x47F7E0, inside the guard decision 0x47FFF0. */
    const uint8_t *p = (const uint8_t *)GGDX_CALL_GUARD_DIR;
    int32_t rel;
    memcpy(&rel, p + 1, 4);
    if (p[0] != 0xE8 || GGDX_CALL_GUARD_DIR + 5 + (uintptr_t)rel != GGDX_FN_GUARD_DIR) {
        log_msg("guard hook: unexpected call site at %08x, not installed", GGDX_CALL_GUARD_DIR);
        return;
    }
    if (patch_call(GGDX_CALL_GUARD_DIR, (void *)guard_dir_thunk, NULL))
        log_msg("guard hook installed (Guard = hold back)");

    /* FUN_00458930 entry: sub esp,8 / push ebx / push ebp. */
    static const uint8_t entry[5] = {0x83, 0xEC, 0x08, 0x53, 0x55};
    if (memcmp((const void *)GGDX_FN_HIT_RESOLVE, entry, 5)) {
        log_msg("hit hook: unexpected bytes at %08x, not installed", GGDX_FN_HIT_RESOLVE);
        return;
    }
    if (patch_jmp(GGDX_FN_HIT_RESOLVE, (void *)hit_entry_thunk, 5))
        log_msg("hit hook installed (walking back with Guard: hit from behind)");
}
