#pragma once
#include <stddef.h>

/* Mod-owned button mapping (isuka_mod.ini). */
void remap_load(void);  /* once, at startup */
void remap_frame(void); /* every frame, right after the game's pad poll */
void ini_path(char *out, size_t n); /* full path of isuka_mod.ini, next to ggdx.exe */
