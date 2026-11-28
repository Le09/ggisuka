#include <windows.h>
#include <string.h>

#include "controls.h"
#include "game.h"
#include "log.h"

/* Per-controller state. Indexed by RAW_PAD index (player+0x1F). */
typedef struct {
    uint32_t prev_phys;  /* physical (unmodified) held bits, last frame */
    int back_frames;     /* consecutive frames of "back" held in a turnable state */
} ctl_t;

static ctl_t g_ctl[4];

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

    uint16_t act;
    memcpy(&act, pl + PL_OFF_ACTION, 2);
    uint32_t back = pl[PL_OFF_FACING] ? PAD_LEFT : PAD_RIGHT;
    uint32_t dirs = phys & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT);

    /* S3: TURN becomes Guard, so it never reaches the game as TURN... */
    uint32_t out = phys & ~turn_mask;

    /* ...except Guard + attack: lane switch, kept from the original game. */
    if (guard && atk_press) {
        out |= turn_mask;
        log_msg("ctl P%d lane switch (atk %04x)", i, atk_press);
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
    uint8_t *base = *(uint8_t **)GGDX_PLAYER_BASE_PTR;
    if (!base)
        return;
    for (int i = 0; i < 4; i++) {
        if (!((const uint8_t *)GGDX_PLAYER_ACTIVE)[i])
            continue;
        update_player(i, base + i * GGDX_PLAYER_STRIDE);
    }
}
