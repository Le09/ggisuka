#pragma once

/* Input-level part of the spec (S1, S1b, S2, S3 walk-back, lane switch).
 * Runs once per frame, after the pad poll and before the game logic, and
 * rewrites RAW_PAD for each human-controlled player. */
void controls_frame(void);

/* Frames of holding back (no Guard) before the character turns (S1b). */
#define TURN_DELAY_FRAMES 10
