/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2019 MediaTek Inc.
 */
#ifndef _TASK_TURBO_H_
#define _TASK_TURBO_H_

#include <linux/list.h>
#include <linux/smp.h>
#include <linux/list_sort.h>
#include <common.h>

#define get_task_turbo_t(p)	\
	(&((struct mtk_task *)&(p)->android_vendor_data1)->turbo_data)
#define get_inherit_task(parent)	\
	((struct task_struct *)((u64)(parent)->android_vendor_data1))

struct list_head;

enum {
	START_INHERIT = -1,
	RWSEM_INHERIT = 0,
	BINDER_INHERIT,
	END_INHERIT,
};

enum {
	SUB_FEAT_LOCK		= 1U << 0,
	SUB_FEAT_BINDER		= 1U << 1,
	SUB_FEAT_SCHED		= 1U << 2,
	SUB_FEAT_FLAVOR_BIGCORE = 1U << 3,
};

enum rwsem_waiter_type {
	RWSEM_WAITING_FOR_WRITE,
	RWSEM_WAITING_FOR_READ
};

struct rwsem_waiter {
	struct list_head list;
	struct task_struct *task;
	enum rwsem_waiter_type type;
	unsigned long timeout;
	bool handoff_set;
};

struct hmp_domain {
	struct cpumask cpus;
	struct cpumask possible_cpus;
	struct list_head hmp_domains;
};

struct cluster_info {
	struct hmp_domain *hmpd;
	unsigned long cpu_perf;
	int cpu;
};

int get_turbo_feats(void);

#endif /* _TASK_TURBO_H_ */
