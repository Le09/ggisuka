#include <windows.h>
#include <string.h>

#include "controls.h"
#include "game.h"
#include "log.h"

/* Per-controller state. Indexed by RAW_PAD index (player+0x1F). */
typedef struct {
    uint32_t prev_phys;  /* physical (unmodified) held bits, last frame */
    int back_frames;     /* consecutive frames of "back" held in a turnable state */
    int lane_wait;       /* 0 idle, 1..LANE_WAIT_FRAMES waiting for a 2nd button, >W done */
    uint32_t lane_atk;   /* attack bit that started the wait */
} ctl_t;

static ctl_t g_ctl[4];
static int g_enabled = 1;
static int g_guard_held[4];
static int g_toggle_down;

static int turnable(uint16_t act)
{
    return act == ACT_NEUTRAL || act == ACT_WALK_FWD || act == ACT_WALK_BACK;
}

static void update_player(int i, uint8_t *pl)
{
    uint8_t pad = pl[PL_OFF_PAD_INDEX];
    if (pad >= 4)
        return;
    uint8_t *ext = *(uint8_t **)(pl + PL_OFF_EXT);
    if (!ext || ext[EXT_OFF_IS_CPU])
        return;

    uint32_t turn_mask, atk_mask = 0;
    memcpy(&turn_mask, ext + EXT_OFF_TURN, 4);
    for (int b = 0; b < 4; b++) {
        uint32_t m;
        memcpy(&m, ext + EXT_OFF_BTN0 + 4 * b, 4);
        atk_mask |= m;
    }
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
     *   two attack buttons  -> FD: send back + the buttons (native FD input)
     *   one attack button   -> lane move: TURN + that button, as in the original.
     * Both start with one button, so a single press is held back for up to
     * LANE_WAIT_FRAMES waiting for a second one. */
    uint32_t atk_held = phys & atk_mask;
    int n_atk = __builtin_popcount(atk_held);
    if (!guard) {
        c->lane_wait = 0;
    } else if (n_atk >= 2) {
        out = (out & ~(PAD_LEFT | PAD_RIGHT)) | back;
        c->lane_wait = LANE_WAIT_FRAMES + 1; /* consumed: no lane move */
    } else if (c->lane_wait == 0 && atk_press) {
        c->lane_wait = 1;
        c->lane_atk = atk_press;
        out &= ~atk_mask;
    } else if (c->lane_wait >= 1 && c->lane_wait <= LANE_WAIT_FRAMES) {
        if (c->lane_wait < LANE_WAIT_FRAMES && n_atk == 1) {
            c->lane_wait++;
            out &= ~atk_mask;
        } else {
            out |= turn_mask | c->lane_atk; /* commit (also if already released) */
            c->lane_wait = LANE_WAIT_FRAMES + 1;
            log_msg("ctl P%d lane move (atk %04x)", i, c->lane_atk);
        }
    } else if (n_atk == 0) {
        c->lane_wait = 0;
    }

    /* S1/S1b: holding back without Guard keeps the native walk-back (which
     * guards) for TURN_DELAY_FRAMES, then turns. Releasing inside the window
     * leaves the double-tap to the game, so backdash (S2) is untouched. */
    if (!guard && dirs == back && turnable(act)) {
        if (++c->back_frames == TURN_DELAY_FRAMES) {
            out |= turn_mask;
            log_msg("ctl P%d turn (act %02x)", i, act);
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
