/*
 * Plasma RTOS — Interactive Diagnostic & Telemetry Shell (`psh`)
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PLASMA_SHELL_H
#define PLASMA_SHELL_H

#include "plasma_types.h"

#define PLASMA_SHELL_MAX_LINE 96u

void            plasma_shell_init(void);
plasma_status_t plasma_shell_exec_line(const char *cmd_line);
bool            plasma_shell_poll_rx(void);

#endif /* PLASMA_SHELL_H */
