#pragma once

/* Mod-owned button mapping (isuka_mod.ini). */
void remap_load(void);  /* once, at startup */
void remap_frame(void); /* every frame, right after the game's pad poll */
