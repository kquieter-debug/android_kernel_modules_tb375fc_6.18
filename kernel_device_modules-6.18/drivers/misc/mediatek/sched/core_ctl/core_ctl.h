/* SPDX-License-Identifier: GPL-2.0 */
/*
 *  * Copyright (c) 2021 MediaTek Inc.
 */
#ifndef _CORE_CTL_H
#define _CORE_CTL_H

#include <linux/types.h>
#include <linux/ioctl.h>

int core_ctl_enable_policy(unsigned int policy);
int core_ctl_set_min_cpus(unsigned int cid, unsigned int min);
int core_ctl_set_max_cpus(unsigned int cid, unsigned int max);
int core_ctl_set_limit_cpus(unsigned int cid, unsigned int min, unsigned int max);
int core_ctl_set_offline_throttle_ms(unsigned int cid, unsigned int throttle_ms);
int core_ctl_set_boost(bool boost);
int core_ctl_set_not_preferred(unsigned int not_preferred_cpus);
int core_ctl_set_up_thres(int cid, unsigned int val);
int core_ctl_force_pause_cpu(unsigned int cpu, bool is_pause);
int core_ctl_set_cpu_busy_thres(unsigned int cid, unsigned int pct);

struct _CORE_CTL_PACKAGE {
	union {
		__u32 cid;
		__u32 cpu;
	};
	union {
		__u32 min;
		__u32 is_pause;
		__u32 throttle_ms;
		__u32 not_preferred_cpus;
		__u32 boost;
		__u32 thres;
		__u32 enable_policy;
	};
	__u32 max;
};

#define CORE_CTL_FORCE_RESUME_CPU               _IOW('g', 1,  struct _CORE_CTL_PACKAGE)
#define CORE_CTL_FORCE_PAUSE_CPU                _IOW('g', 2,  struct _CORE_CTL_PACKAGE)
#define CORE_CTL_SET_OFFLINE_THROTTLE_MS        _IOW('g', 3,  struct _CORE_CTL_PACKAGE)
#define CORE_CTL_SET_LIMIT_CPUS                 _IOW('g', 4,  struct _CORE_CTL_PACKAGE)
#define CORE_CTL_SET_NOT_PREFERRED              _IOW('g', 5, struct _CORE_CTL_PACKAGE)
#define CORE_CTL_SET_BOOST                      _IOW('g', 6, struct _CORE_CTL_PACKAGE)
#define CORE_CTL_SET_UP_THRES                   _IOW('g', 7, struct _CORE_CTL_PACKAGE)
#define CORE_CTL_ENABLE_POLICY                  _IOW('g', 8, struct _CORE_CTL_PACKAGE)
#define CORE_CTL_SET_CPU_BUSY_THRES             _IOW('g', 9, struct _CORE_CTL_PACKAGE)

#endif /* _CORE_CTL_H */
