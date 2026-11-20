/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _MTK_KEYS_H
#define _MTK_KEYS_H

#include <linux/timer.h>
#include <linux/workqueue.h>

/* Combined power + volume-down force-shutdown state shared by kpd/pmic-keys. */
extern int pwrkey_dn, voldn_dn;
extern struct work_struct force_shutdown_w;
extern struct timer_list com_key_timer;

void force_shutdown_timeout(struct timer_list *t);
int ktf_mtk_kpd_test(char *str);
int ktf_mtk_pmic_kpd_test(char *str);

#endif /* _MTK_KEYS_H */
