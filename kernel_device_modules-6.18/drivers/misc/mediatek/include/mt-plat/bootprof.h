/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __MT_PLAT_BOOTPROF_H
#define __MT_PLAT_BOOTPROF_H

#include <linux/types.h>

bool mt_boot_finish(void);
void bootprof_log_boot(char *str);

#endif /* __MT_PLAT_BOOTPROF_H */
