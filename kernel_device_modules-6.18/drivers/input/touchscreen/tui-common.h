/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2016 MediaTek Inc.
 */
#ifndef _TUI_COMMON_H
#define _TUI_COMMON_H

void register_tpd_tui_request(int (*enter_func)(void), int (*exit_func)(void));
int tpd_enter_tui(void);
int tpd_exit_tui(void);

#endif /* _TUI_COMMON_H */
