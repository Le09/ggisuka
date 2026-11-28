#pragma once

/* S6 guard indicator (purple barrier) + real FD barrier recoloured green. */
void indicator_install(void);
void indicator_frame(void); /* every frame, after controls_frame() */
