#pragma once

/* Opens isuka_mod.log next to the game executable (truncates). */
void log_open(void);
void log_close(void);

/* printf-style; each call is flushed so the log survives crashes. */
void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Hex dump of `len` bytes at `addr`, prefixed with `label`. */
void log_hex(const char *label, const void *addr, unsigned len);
