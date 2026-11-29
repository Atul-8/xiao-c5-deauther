#pragma once

#include <stdint.h>
#include <stddef.h>

void cli_init(void);

/* Bytes from any transport — assembles lines, runs commands. */
void cli_feed(const char *bytes, size_t len);

/* Run one complete command line (no trailing newline needed). Used by the
 * on-device round-display UI so both front-ends share one command path. */
void cli_exec(const char *line);
