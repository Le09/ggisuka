#include <windows.h>
#include <string.h>

#include "game.h"
#include "log.h"
#include "mod.h"
#include "patch.h"
#include "probe.h"
#include "controls.h"

/* Spec features from README.md. Each one is installed only once the
 * addresses it depends on are known (non-zero in game.h). */

typedef void (*void_fn)(void);
static void_fn g_orig_pad_update;

/* Replaces `call FUN_004839C0` in the frame tick: the pad has just been
 * polled and the game logic hasn't run yet, so this is where per-frame
 * input rewriting happens. */
static void frame_hook(void)
{
    g_orig_pad_update();
    controls_frame();
    probe_frame();
}

static void install_frame_hook(void)
{
    /* Verify the call site before touching it: E8 rel32 -> FUN_004839C0. */
    const uint8_t *p = (const uint8_t *)GGDX_CALL_PAD_UPDATE;
    int32_t rel;
    memcpy(&rel, p + 1, 4);
    if (p[0] != 0xE8 || GGDX_CALL_PAD_UPDATE + 5 + (uintptr_t)rel != GGDX_FN_PAD_UPDATE) {
        log_msg("frame hook: unexpected call site at %08x, not installed", GGDX_CALL_PAD_UPDATE);
        return;
    }
    g_orig_pad_update = (void_fn)GGDX_FN_PAD_UPDATE;
    if (patch_call(GGDX_CALL_PAD_UPDATE, (void *)frame_hook, NULL))
        log_msg("frame hook installed at %08x", GGDX_CALL_PAD_UPDATE);
}

/* S1/S1b/S2/S3 (input level) live in controls.c, driven by the frame hook.
 * Still to do: Guard standing still blocks both sides (S4), guard indicator (S6). */

static void install_boost_dash(void)         /* S5, roadmap P5 */
{
    log_msg("S5 boost dash: not implemented yet");
}

static void install_guard_indicator(void)    /* S6, roadmap P6 */
{
    log_msg("S6 guard indicator: not implemented yet");
}

void mod_init(void)
{
    install_frame_hook();
    log_msg("controls: TURN->Guard, lane switch = Guard+attack, turn after %d frames of back",
            TURN_DELAY_FRAMES);
    install_boost_dash();
    install_guard_indicator();
}
