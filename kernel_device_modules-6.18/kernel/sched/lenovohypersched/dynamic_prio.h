#ifndef _DYNAMIC_PRIO_H
#define _DYNAMIC_PRIO_H

#include "lenovo_hypersched.h"

int init_lenovo_dynamic_task_struct(struct lenovo_task_struct *ltsk);
/* Caller holds lda.lock, including IRQ state; never enters the core setter. */
void lenovo_priority_request_locked(struct task_struct *p,
				    struct lenovo_dynamic_attribute *lda);
void probe_android_rvh_lenovo_sched_txn(void *unused, struct task_struct *p,
		const struct lenovo_sched_txn *txn, int *prepare_error);

enum dyn_switched_flag_bits {
	RAISED_KTHREAD = 0,
	LONG_RT_DOWNGRADE,
	HYPER_BOOSTED,
	BINDER_DEFERRED_RESTORE,
};
#define RESTORE_ON_SLEEP (BIT(RAISED_KTHREAD) | BIT(LONG_RT_DOWNGRADE) | \
			  BIT(BINDER_DEFERRED_RESTORE))
void reset_dyn_prio_on_sleep(struct task_struct *p);
#endif
