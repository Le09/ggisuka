#pragma once

/* Input-level part of the spec (S1, S1b, S2, S3 walk-back, lane switch).
 * Runs once per frame, after the pad poll and before the game logic, and
 * rewrites RAW_PAD for each human-controlled player. */
void controls_frame(void);

/* Frames of holding back (no Guard) before the character turns (S1b). */
#define TURN_DELAY_FRAMES 5

/* Guard + one attack button waits this long for a second button (-> FD)
 * before committing to a lane move. */
#define LANE_WAIT_FRAMES 2

/* Guard button physically held by player slot `idx` (0..3), this frame.
 * 0 when the controls are toggled off. */
int controls_guard_held(int idx);

/* Patches the game's guard decision so Guard counts as holding back. */
void controls_install(void);
