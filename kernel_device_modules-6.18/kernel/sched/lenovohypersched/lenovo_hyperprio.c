// SPDX-License-Identifier: GPL-2.0-only
#include <linux/rcupdate.h>
#include "dynamic_prio.h"

/* Atomic callers only record intent. The worker owns all scheduler writes. */
int set_hyper_prio(struct task_struct *p, unsigned int prio)
{
	struct lenovo_task_struct *ltsk;
	struct lenovo_dynamic_attribute *lda;
	unsigned long flags;

	if (!p)
		return -EINVAL;
	if (!lenovo_sched_active())
		return -ENODEV;
	if (prio > HYPER_PRIO_WIDTH)
		prio = HYPER_PRIO_WIDTH;
	ltsk = get_lenovo_task_struct(p);
	lda = ltsk ? smp_load_acquire(&ltsk->lda) : NULL;
	if (!lda)
		return -ENOMEM;
	spin_lock_irqsave(&lda->lock, flags);
	lda->normal_hyper_ux_prio = prio;
	/* Repeating the request explicitly retries a previously failed generation. */
	lenovo_priority_request_locked(p, lda);
	spin_unlock_irqrestore(&lda->lock, flags);
	return 0;
}

void set_cgroup_hyper_prio(struct task_struct *p)
{
	struct lenovo_task_struct *ltsk;
	struct lenovo_dynamic_attribute *lda;
	unsigned long flags;
	unsigned int prio;

	if (!p || !lenovo_sched_active())
		return;
	ltsk = get_lenovo_task_struct(p);
	lda = ltsk ? smp_load_acquire(&ltsk->lda) : NULL;
	if (!lda)
		return;
	rcu_read_lock();
	prio = min(uclamp_hyper_prio(p), (unsigned int)HYPER_PRIO_WIDTH);
	rcu_read_unlock();
	spin_lock_irqsave(&lda->lock, flags);
	if (prio != lda->hyper_ux_boost[HYPER_BOOST_CGROUP]) {
		lda->hyper_ux_boost[HYPER_BOOST_CGROUP] = prio;
		if (get_max_hyper_boost(p))
			__set_bit(HYPER_BOOSTED, &lda->dyn_switched_flag);
		else
			__clear_bit(HYPER_BOOSTED, &lda->dyn_switched_flag);
		lenovo_priority_request_locked(p, lda);
	}
	spin_unlock_irqrestore(&lda->lock, flags);
}
