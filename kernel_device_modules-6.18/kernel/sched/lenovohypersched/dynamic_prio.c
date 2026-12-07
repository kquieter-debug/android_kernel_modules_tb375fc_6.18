// SPDX-License-Identifier: GPL-2.0-only
/* Lenovo priority requests: rq/pi -> lda is allowed, lda -> rq/pi is not. */
#include <linux/slab.h>
#include <linux/sched/task.h>
#include "dynamic_prio.h"

static struct workqueue_struct *lenovo_priority_wq;

int lenovo_priority_workqueue_init(void)
{
	lenovo_priority_wq = alloc_workqueue("lenovo_priority", WQ_UNBOUND | WQ_MEM_RECLAIM, 0);
	return lenovo_priority_wq ? 0 : -ENOMEM;
}

void lenovo_priority_workqueue_destroy(void)
{
	destroy_workqueue(lenovo_priority_wq);
	lenovo_priority_wq = NULL;
}

/* Caller owns lda.lock. */
unsigned int get_max_hyper_boost(struct task_struct *p)
{
	struct lenovo_task_struct *ltsk = get_lenovo_task_struct(p);
	unsigned int i, highest = 0;

	if (!ltsk || !ltsk->lda)
		return 0;
	for (i = 0; i < HYPER_BOOST_TYPE_MAX; i++)
		highest = max(highest, (unsigned int)ltsk->lda->hyper_ux_boost[i]);
	return highest;
}

static unsigned int desired_priority(struct task_struct *p,
				     struct lenovo_dynamic_attribute *lda)
{
	return max(lda->normal_hyper_ux_prio, get_max_hyper_boost(p));
}

void lenovo_priority_request_locked(struct task_struct *p,
				    struct lenovo_dynamic_attribute *lda)
{
	lockdep_assert_held(&lda->lock);
	lda->desired_generation++;
	lda->last_error = 0;
	if (!lda->worker_owned) {
		/* One independent task reference for the entire owned work cycle. */
		get_task_struct(p);
		lda->worker_owned = true;
		queue_work(lenovo_priority_wq, &lda->work);
	}
}

static bool same_token(const struct lenovo_sched_token *a,
		       const struct lenovo_sched_token *b)
{
	return a->generation == b->generation && a->external_epoch == b->external_epoch;
}

static bool same_attr(const struct sched_attr *a, const struct sched_attr *b)
{
	return a->sched_policy == b->sched_policy &&
		a->sched_priority == b->sched_priority &&
		a->sched_nice == b->sched_nice &&
		a->sched_flags == b->sched_flags &&
		a->sched_runtime == b->sched_runtime;
}

void probe_android_rvh_lenovo_sched_txn(void *unused, struct task_struct *p,
		const struct lenovo_sched_txn *txn, int *prepare_error)
{
	struct lenovo_task_struct *ltsk;
	struct lenovo_dynamic_attribute *lda;
	unsigned long irqflags;
	int error = -ESTALE;

	/* Inactive/partially registered modules cannot approve worker writes. */
	if (!lenovo_tasks_ready())
		return;
	ltsk = get_lenovo_task_struct(p);
	lda = ltsk ? READ_ONCE(ltsk->lda) : NULL;
	if (!lda)
		return;
	spin_lock_irqsave(&lda->lock, irqflags);
	if (txn->origin != LENOVO_SCHED_WORKER) {
		if (txn->phase == LENOVO_SCHED_FINISH && !txn->result) {
			/* Normal setters and explicit same-nice intent win atomically. */
			lda->external_epoch++;
			lda->desired_generation++;
			lda->completed_generation = lda->desired_generation;
			lda->normal_hyper_ux_prio = 0;
			memset(lda->hyper_ux_boost, 0, sizeof(lda->hyper_ux_boost));
			lda->dyn_switched_flag = 0;
			lda->baseline_valid = false;
			lda->provisional_valid = false;
			lda->last_error = 0;
			clear_hyper_flags(p);
		}
		goto out;
	}
	if (txn->phase == LENOVO_SCHED_PREPARE) {
		if (!lenovo_sched_active()) {
			error = -ENODEV;
			goto prepare_out;
		}
		if (!lda->worker_owned || txn->token.generation != lda->desired_generation ||
		    txn->token.external_epoch != lda->external_epoch ||
		    !same_token(&txn->token, &lda->inflight_token))
			goto prepare_out;
		if (lda->inflight_boost) {
			if (txn->after.sched_policy != SCHED_RR ||
			    txn->after.sched_priority < 1 ||
			    txn->after.sched_priority > HYPER_PRIO_WIDTH ||
			    txn->after.sched_priority != lda->desired.sched_priority) {
				error = -EINVAL;
				goto prepare_out;
			}
			/* Transient boosts must not lower an existing higher RT task. */
			if (!lda->normal_hyper_ux_prio &&
			    rt_policy(txn->before.sched_policy) &&
			    txn->before.sched_priority > HYPER_PRIO_WIDTH) {
				error = -EALREADY;
				goto prepare_out;
			}
			if (!lda->baseline_valid) {
				lda->provisional = txn->before;
				lda->provisional_valid = true;
			}
		} else if (!lda->baseline_valid ||
			   lda->baseline_epoch != txn->token.external_epoch ||
			   !same_attr(&txn->after, &lda->baseline)) {
			error = -ESTALE;
			goto prepare_out;
		}
		error = 0;
prepare_out:
		if (prepare_error)
			*prepare_error = error;
	} else if (same_token(&txn->token, &lda->inflight_token) &&
		   txn->token.external_epoch == lda->external_epoch) {
		/* New desired generations may coexist with this prepared transaction. */
		if (!txn->result) {
			if (lda->provisional_valid) {
				lda->baseline = lda->provisional;
				lda->baseline_epoch = txn->token.external_epoch;
				lda->baseline_valid = true;
			}
			lda->applied = txn->after;
			lda->applied_generation = txn->token.generation;
			if (lda->inflight_boost)
				set_hyper_flags(p);
			else {
				lda->baseline_valid = false;
				clear_hyper_flags(p);
			}
		}
		lda->provisional_valid = false;
	}
out:
	spin_unlock_irqrestore(&lda->lock, irqflags);
}

static void lenovo_priority_worker(struct work_struct *work)
{
	struct lenovo_dynamic_attribute *lda = container_of(work, struct lenovo_dynamic_attribute, work);
	struct task_struct *p = lenovotsk_to_tsk(lda->ltsk);
	struct lenovo_sched_token token;
	struct sched_attr attr;
	unsigned long flags;
	unsigned int prio;
	int ret;

	for (;;) {
		spin_lock_irqsave(&lda->lock, flags);
		if (lda->completed_generation == lda->desired_generation) {
			/* Requesters observing idle must take a new independent reference. */
			lda->worker_owned = false;
			spin_unlock_irqrestore(&lda->lock, flags);
			put_task_struct(p);
			return;
		}
		token.generation = lda->desired_generation;
		token.external_epoch = lda->external_epoch;
		prio = desired_priority(p, lda);
		memset(&attr, 0, sizeof(attr));
		attr.size = sizeof(attr);
		lda->inflight_boost = prio != 0;
		if (prio) {
			attr.sched_policy = SCHED_RR;
			attr.sched_priority = prio;
		} else if (lda->baseline_valid) {
			attr = lda->baseline;
		} else {
			/* Nothing was ever applied; cancellation needs no core mutation. */
			lda->completed_generation = token.generation;
			lda->last_error = 0;
			spin_unlock_irqrestore(&lda->lock, flags);
			continue;
		}
		lda->inflight_token = token;
		lda->desired = attr;
		lda->provisional_valid = false;
		spin_unlock_irqrestore(&lda->lock, flags);

		/* Normal PI path, in process context, with no vendor/pi/rq locks held. */
		ret = sched_setattr_lenovo_worker(p, &attr, &token);

		spin_lock_irqsave(&lda->lock, flags);
		if (token.external_epoch == lda->external_epoch) {
			lda->completed_generation = token.generation;
			if (token.generation == lda->desired_generation)
				lda->last_error = ret;
			lda->provisional_valid = false;
		}
		spin_unlock_irqrestore(&lda->lock, flags);
		/* Failed same-generation requests are completed once, never spun. */
	}
}

int init_lenovo_dynamic_task_struct(struct lenovo_task_struct *ltsk)
{
	struct lenovo_dynamic_attribute *lda;

	if (ltsk->lda)
		return 0;
	lda = kzalloc(sizeof(*lda), GFP_ATOMIC);
	if (!lda)
		return -ENOMEM;
	spin_lock_init(&lda->lock);
	INIT_WORK(&lda->work, lenovo_priority_worker);
	lda->ltsk = ltsk;
	/* task_lock serializes publication with late-fork/backfill/proc retry. */
	smp_store_release(&ltsk->lda, lda);
	return 0;
}

void reset_dyn_prio_on_sleep(struct task_struct *p)
{
	struct lenovo_task_struct *ltsk = get_lenovo_task_struct(p);
	struct lenovo_dynamic_attribute *lda = ltsk ? READ_ONCE(ltsk->lda) : NULL;
	unsigned long flags;

	if (!lenovo_sched_active() || !lda)
		return;
	spin_lock_irqsave(&lda->lock, flags);
	if (lda->dyn_switched_flag & RESTORE_ON_SLEEP) {
		lda->dyn_switched_flag &= ~RESTORE_ON_SLEEP;
		lenovo_priority_request_locked(p, lda);
	}
	spin_unlock_irqrestore(&lda->lock, flags);
}
