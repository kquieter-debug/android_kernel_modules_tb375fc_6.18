/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2015 MediaTek Inc.
 */

#ifndef __MBOOT_PARAMS_INTERNAL_H__
#define __MBOOT_PARAMS_INTERNAL_H__
#define MBOOT_PARAMS_EXP_TYPE_MAGIC 0xaeedead0
#define MBOOT_PARAMS_EXP_TYPE_DEC(exp_type) \
	((exp_type ^ MBOOT_PARAMS_EXP_TYPE_MAGIC) < 16 ? \
	 exp_type ^ MBOOT_PARAMS_EXP_TYPE_MAGIC : exp_type)

/* Prototypes of the mboot_params.c functions that keep external linkage. The two platform
 * hooks are __weak at their definition; the four others have no caller at present.
 */
struct seq_file;

void aee_disable_mboot_params_write(void);
void mboot_params_enable_console(int enabled);
unsigned long *aee_rr_rec_gz_irq_pa(void);
void aee_rr_show_ptp_gpu_volt_1(struct seq_file *m);
int mt_reg_dump(char *buf);
int mt_lastbus_dump(char *buf);

#endif
