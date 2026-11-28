#pragma once

/* Called once from DllMain after the exe version check passed.
 * Must not block or load libraries (loader lock is held). */
void mod_init(void);
