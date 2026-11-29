#pragma once
#include <stdint.h>

/* GG Boost start point (stage + section), F7 menu. */
void boost_install(void);
void boost_frame(void); /* every frame, from the frame hook */

/* The menu picture while the menu is open: BGRA pixels, top row first.
 * Returns 0 when closed, else a version number that changes with the
 * picture. */
int boost_menu_image(const uint8_t **px, unsigned *w, unsigned *h);

/* Hint shown in the main menu while GG Boost is highlighted (same contract). */
int boost_hint_image(const uint8_t **px, unsigned *w, unsigned *h);
