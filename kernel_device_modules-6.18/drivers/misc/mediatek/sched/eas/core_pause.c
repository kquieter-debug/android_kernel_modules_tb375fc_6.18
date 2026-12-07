// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/init.h>
#include <linux/sched.h>
#include <linux/sched/isolation.h>
#include <linux/sched/clock.h>
#include <uapi/linux/sched/types.h>
#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <linux/cpumask.h>
#include <linux/seq_file.h>
#include <linux/energy_model.h>
#include <linux/topology.h>
#include <linux/sched/topology.h>
#include <trace/events/sched.h>
#include <trace/hooks/sched.h>
#include <linux/cpu.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/sched/cputime.h>
#include <sched/sched.h>
#include "sched_sys_common.h"
#include <linux/types.h>
#include <linux/jiffies.h>
#include <linux/kthread.h>
#include <linux/printk.h>
#include <linux/sched/task.h>
#include <linux/sysfs.h>
#include <linux/wait.h>
#include "eas_plus.h"
#include "eas_trace.h"

#ifdef CONFIG_HOTPLUG_CPU

static DEFINE_RAW_SPINLOCK(sched_pause_lock);
static DEFINE_RAW_SPINLOCK(drain_pending_lock);

#define DRAIN_MAX_SELECTIONS 256
#define DRAIN_MAX_RETRIES 8

struct pause_drain_result {
	unsigned int selections;
	unsigned int retries;
	unsigned int migrated;
	unsigned int percpu;
	unsigned int pinned;
	bool budget_exhausted;
};

struct pause_cpu_drain {
	u64 generation;
	unsigned long next_retry;
	unsigned int retry_step;
	int last_result;
	struct pause_drain_result last;
};

struct pause_thread_data {
	cpumask_t cpus_to_drain;
	struct pause_cpu_drain cpu[NR_CPUS];
	u64 wake_seq;
};

struct pause_drain_work {
	unsigned int cpu;
	u64 generation;
	struct pause_drain_result result;
};

static struct pause_thread_data drain_data;
static DECLARE_WAIT_QUEUE_HEAD(drain_wait);
static struct task_struct *pause_drain_thread;

/* Generation changes cancel queued work without taking a lock under rq/pi. */
static bool drain_work_current(const struct pause_drain_work *work)
{
	return READ_ONCE(drain_data.cpu[work->cpu].generation) == work->generation;
}

static void detach_one_task_clone(struct task_struct *p, struct rq *rq,
				  struct list_head *tasks)
{
	lockdep_assert_rq_held(rq);

	deactivate_task(rq, p, DEQUEUE_NOCLOCK);
	list_add(&p->se.group_node, tasks);
}

static void attach_tasks_clone(struct list_head *tasks, struct rq *rq)
{
	struct task_struct *p;

	lockdep_assert_rq_held(rq);

	while (!list_empty(tasks)) {
		p = list_first_entry(tasks, struct task_struct, se.group_node);
		list_del_init(&p->se.group_node);

		WARN_ON(task_rq(p) != rq);
		activate_task(rq, p, 0);
		/* Matches the reference retained when the task was detached. */
		put_task_struct(p);
	}
}

static inline void
rq_relock(struct rq *rq, struct rq_flags *rf)
	__acquires(rq->lock)
{
	raw_spin_rq_lock(rq);
	rq_repin_lock(rq, rf);
	update_rq_clock(rq);
}

static int migrate_tasks(struct rq *source_rq, struct rq_flags *rf,
			 struct pause_drain_work *work)
{
	struct rq *rq = source_rq;
	struct task_struct *next, *stop = rq->stop;
	LIST_HEAD(retained_tasks);
	struct rq_flags source_rf;
	unsigned int retries = 0;
	bool pinned = false;
	int dest_cpu, ret = 0;

	lockdep_assert_rq_held(rq);
	if (!stop || !task_current(rq, stop) || !task_current_donor(rq, stop))
		return -EAGAIN;

	/* The dedicated picker skips stop without changing stopper identity. */
	update_rq_clock(rq);
	source_rf = *rf;
#ifdef CONFIG_SCHED_DEBUG
	source_rf.clock_update_flags |= RQCF_UPDATED;
#endif

	for (;;) {
		if (!drain_work_current(work)) {
			ret = -EAGAIN;
			break;
		}
		if (rq->nr_running == 1)
			break;
		if (work->result.selections == DRAIN_MAX_SELECTIONS) {
			work->result.budget_exhausted = true;
			ret = -EAGAIN;
			break;
		}

		next = pick_migrate_task(rq, rf);
		work->result.selections++;

		/* The core picker preserves server state and SCX deferred work. */
		if (next == RETRY_TASK) {
			work->result.retries++;
			if (++retries == DRAIN_MAX_RETRIES) {
				ret = -EAGAIN;
				break;
			}
			continue;
		}
		retries = 0;
		if (next == rq->idle)
			break;
		if (!next || next == stop || task_current(rq, next) ||
		    task_current_donor(rq, next) || task_on_cpu(rq, next)) {
			ret = -EAGAIN;
			break;
		}

		/* Keep @next alive across the rq -> pi -> rq lock handoff. */
		get_task_struct(next);
		rq_unlock(rq, rf);
		raw_spin_lock(&next->pi_lock);
		rq_relock(rq, rf);

		if (!drain_work_current(work)) {
			ret = -EAGAIN;
			goto put_next;
		}
		if (task_rq(next) != rq || !task_on_rq_queued(next)) {
			raw_spin_unlock(&next->pi_lock);
			put_task_struct(next);
			continue;
		}
		if (next == stop || task_current(rq, next) ||
		    task_current_donor(rq, next) || task_on_cpu(rq, next)) {
			ret = -EAGAIN;
			goto put_next;
		}

		if (is_per_cpu_kthread(next) || is_migration_disabled(next)) {
			if (is_per_cpu_kthread(next)) {
				work->result.percpu++;
			} else {
				work->result.pinned++;
				pinned = true;
			}
			detach_one_task_clone(next, rq, &retained_tasks);
			raw_spin_unlock(&next->pi_lock);
			/* The retained list owns the reference until reattachment. */
			continue;
		}

		dest_cpu = select_fallback_rq(source_rq->cpu, next);
		if (dest_cpu == source_rq->cpu || dest_cpu >= nr_cpu_ids ||
		    !drain_work_current(work)) {
			ret = -EAGAIN;
			goto put_next;
		}

		rq = __migrate_task(rq, rf, next, dest_cpu);
		if (rq != source_rq) {
			work->result.migrated++;
			rq_unlock(rq, rf);
			rq = source_rq;
			*rf = source_rf;
			rq_relock(rq, rf);
		} else {
			/* Destination eligibility can change; do not pick forever. */
			ret = -EAGAIN;
		}
put_next:
		raw_spin_unlock(&next->pi_lock);
		put_task_struct(next);
		if (ret)
			break;
	}

	/* No exit may strand a task in TASK_ON_RQ_MIGRATING. */
	attach_tasks_clone(&retained_tasks, rq);
	return ret ?: (pinned ? -EAGAIN : 0);
}

static int drain_rq_cpu_stop(void *data)
{
	struct pause_drain_work *work = data;
	struct rq *rq = this_rq();
	struct rq_flags rf;
	int ret;

	if (rq->cpu != work->cpu || !drain_work_current(work))
		return -EAGAIN;

	rq_lock_irqsave(rq, &rf);
	ret = migrate_tasks(rq, &rf, work);
	rq_unlock_irqrestore(rq, &rf);

	return ret;
}

static int cpu_drain_rq(struct pause_drain_work *work)
{
	unsigned int cpu = work->cpu;

	if (!drain_work_current(work))
		return -EAGAIN;
	if (!cpu_online(cpu) || !cpu_active(cpu))
		return 0;
	if (available_idle_cpu(cpu))
		return 0;

	return stop_one_cpu(cpu, drain_rq_cpu_stop, work);
}

static unsigned long drain_retry_delay(unsigned int step)
{
	static const unsigned int retry_ms[] = { 20, 40, 80, 160, 320, 640, 1000 };

	return max(1UL, msecs_to_jiffies(retry_ms[min_t(unsigned int, step,
						ARRAY_SIZE(retry_ms) - 1)]));
}

static int try_drain_rqs(void *data)
{
	struct pause_thread_data *drain = data;
	unsigned long flags;

	while (!kthread_should_stop()) {
		struct pause_drain_work work = { };
		struct pause_cpu_drain *state;
		long timeout = MAX_SCHEDULE_TIMEOUT;
		unsigned long now;
		u64 observed_seq;
		int cpu, selected = -1, ret;
		bool completed = false;

		raw_spin_lock_irqsave(&drain_pending_lock, flags);
		observed_seq = drain->wake_seq;
		now = jiffies;
		for_each_cpu(cpu, &drain->cpus_to_drain) {
			unsigned long due = drain->cpu[cpu].next_retry;

			if (time_after_eq(now, due)) {
				selected = cpu;
				work.cpu = cpu;
				work.generation = drain->cpu[cpu].generation;
				break;
			}
			timeout = min_t(long, timeout, due - now);
		}
		raw_spin_unlock_irqrestore(&drain_pending_lock, flags);

		if (selected < 0) {
			/* A durable sequence closes the unlock-to-wait wakeup window. */
			wait_event_interruptible_timeout(drain_wait,
				kthread_should_stop() ||
				READ_ONCE(drain->wake_seq) != observed_seq, timeout);
			continue;
		}

		ret = cpu_drain_rq(&work);

		raw_spin_lock_irqsave(&drain_pending_lock, flags);
		state = &drain->cpu[selected];
		/* Old completion must not clear resume -> re-pause's new request. */
		if (cpumask_test_cpu(selected, &drain->cpus_to_drain) &&
		    state->generation == work.generation) {
			state->last = work.result;
			state->last_result = ret;
			completed = true;
			if (!ret) {
				cpumask_clear_cpu(selected, &drain->cpus_to_drain);
				state->retry_step = 0;
			} else {
				state->next_retry = jiffies + drain_retry_delay(state->retry_step);
				if (state->retry_step < 6)
					state->retry_step++;
			}
		}
		raw_spin_unlock_irqrestore(&drain_pending_lock, flags);

		if (completed && ret)
			pr_warn_ratelimited("pause drain cpu%u gen%llu ret=%d picks=%u retries=%u moved=%u percpu=%u pinned=%u budget=%u\n",
				work.cpu, (unsigned long long)work.generation, ret,
				work.result.selections, work.result.retries,
				work.result.migrated, work.result.percpu,
				work.result.pinned, work.result.budget_exhausted);
	}

	return 0;
}

static int pause_cpus(struct cpumask *cpus)
{
	int err = 0;
	int cpu;
	cpumask_t requested_cpus;
	u64 start_time = sched_clock();
	unsigned long flags;
	cpumask_t unpaused;
	bool queued = false;

	raw_spin_lock_irqsave(&sched_pause_lock, flags);
	cpumask_copy(&requested_cpus, cpus);

	cpumask_andnot(cpus, cpus, cpu_pause_mask);

	/* No cpu need to pause */
	if (cpumask_empty(cpus)) {
		err = 1;
		goto unlock;
	}

	for_each_cpu(cpu, cpus) {
		/* Update cpu pause mask */
		cpumask_set_cpu(cpu, cpu_pause_mask);
	}

	/* IRQ state belongs to the outer pause lock; never overwrite flags. */
	raw_spin_lock(&drain_pending_lock);
	for_each_cpu(cpu, cpus) {
		struct pause_cpu_drain *state = &drain_data.cpu[cpu];

		WRITE_ONCE(state->generation, state->generation + 1);
		state->retry_step = 0;
		state->next_retry = jiffies;
		state->last_result = -EINPROGRESS;
		memset(&state->last, 0, sizeof(state->last));
		cpumask_set_cpu(cpu, &drain_data.cpus_to_drain);
	}
	WRITE_ONCE(drain_data.wake_seq, drain_data.wake_seq + 1);
	queued = true;
	raw_spin_unlock(&drain_pending_lock);

#if IS_ENABLED(CONFIG_MTK_THERMAL_INTERFACE)
	cpumask_andnot(&unpaused, cpu_possible_mask, cpu_pause_mask);
	set_cpu_active_bitmask(cpumask_bits(&unpaused)[0]);
#endif

unlock:
	raw_spin_unlock_irqrestore(&sched_pause_lock, flags);
	if (queued)
		wake_up_interruptible(&drain_wait);
	trace_sched_pause_cpus(&requested_cpus, cpus, start_time, 1, err, cpu_pause_mask);

	/* Zero accepts the pause request; draining completes asynchronously. */
	return err;
}

int resume_cpus(struct cpumask *cpus)
{
	int err = 0;
	int cpu;
	cpumask_t requested_cpus;
	unsigned long flags;
	u64 start_time = sched_clock();
	cpumask_t unpaused;

	raw_spin_lock_irqsave(&sched_pause_lock, flags);
	cpumask_copy(&requested_cpus, cpus);

	cpumask_and(cpus, cpus, cpu_pause_mask);

	/* No cpu need to resume */
	if (cpumask_empty(cpus)) {
		err = 1;
		goto unlock;
	}

	for_each_cpu(cpu, cpus) {
		/* Update cpu pause mask */
		cpumask_clear_cpu(cpu, cpu_pause_mask);
	}

	raw_spin_lock(&drain_pending_lock);
	for_each_cpu(cpu, cpus) {
		struct pause_cpu_drain *state = &drain_data.cpu[cpu];

		WRITE_ONCE(state->generation, state->generation + 1);
		cpumask_clear_cpu(cpu, &drain_data.cpus_to_drain);
		state->retry_step = 0;
		state->last_result = -ECANCELED;
		memset(&state->last, 0, sizeof(state->last));
	}
	WRITE_ONCE(drain_data.wake_seq, drain_data.wake_seq + 1);
	raw_spin_unlock(&drain_pending_lock);

#if IS_ENABLED(CONFIG_MTK_THERMAL_INTERFACE)
	cpumask_andnot(&unpaused, cpu_possible_mask, cpu_pause_mask);
	set_cpu_active_bitmask(cpumask_bits(&unpaused)[0]);
#endif

unlock:
	raw_spin_unlock_irqrestore(&sched_pause_lock, flags);
	if (!err)
		wake_up_interruptible(&drain_wait);
	trace_sched_pause_cpus(&requested_cpus, cpus, start_time, 0, err, cpu_pause_mask);

	return err;
}
EXPORT_SYMBOL(resume_cpus);

int sched_pause_cpu(int cpu)
{
	int err = 0;
	struct cpumask cpu_pause_req;
	struct device *cpu_dev;
	cpumask_t avail_cpus;

	if ((cpu >= nr_cpu_ids) || (cpu < 0)) {
		err = -EINVAL;
		return err;
	}

	if (!cpu_online(cpu) || !cpu_active(cpu)) {
		err = -EBUSY;
		return err;
	}

	cpu_dev = get_cpu_device(cpu);
	if (!cpu_dev) {
		err = -ENODEV;
		return err;
	}

	/* Prevent to pause the last 32 bit CPU */
	if (cpu_dev->offline_disabled == true) {
		err = -EBUSY;
		return err;
	}

	cpumask_andnot(&avail_cpus, cpu_active_mask, cpu_pause_mask);

	/* We cannot pause ALL cpus in the system */
	if (cpumask_weight(&avail_cpus) == 1) {
		err = -EBUSY;
		return err;
	}

	cpumask_clear(&cpu_pause_req);
	cpumask_set_cpu(cpu, &cpu_pause_req);

	err = pause_cpus(&cpu_pause_req);

	return err;
}
EXPORT_SYMBOL(sched_pause_cpu);

int sched_resume_cpu(int cpu)
{
	int err = 0;
	struct cpumask cpu_resume_req;

	if ((cpu >= nr_cpu_ids) || (cpu < 0)) {
		err = -EINVAL;
		return err;
	}

	if (!cpu_online(cpu) || !cpu_active(cpu)) {
		err = -EBUSY;
		return err;
	}

	cpumask_clear(&cpu_resume_req);
	cpumask_set_cpu(cpu, &cpu_resume_req);

	err = resume_cpus(&cpu_resume_req);

	return err;
}
EXPORT_SYMBOL(sched_resume_cpu);

static void hook_rvh_is_cpus_allowed(void *unused, struct task_struct *p, int cpu, bool *allowed)
{
	if (cpu_paused(cpu)) {
		if (is_per_cpu_kthread(p))
			*allowed = true;
		else
			*allowed = false;
	}
}

static void hook_rvh_set_cpus_allowed_by_task(void __always_unused *data,
			const struct cpumask *cpu_valid_mask, const struct cpumask *new_mask,
			struct task_struct *p, unsigned int *dest_cpu)
{
	cpumask_t avail_cpus, valid_mask, new;
	int best_cpu;

	if (cpu_paused(*dest_cpu)) {
		cpumask_andnot(&avail_cpus, cpu_valid_mask, cpu_pause_mask);

		best_cpu = cpumask_any_and_distribute(&avail_cpus, new_mask);

		if (best_cpu >= nr_cpu_ids) {
			/* If p is a kthread, ignore pause mask. */
			if (p->flags & PF_KTHREAD)
				cpumask_and(&avail_cpus, cpu_valid_mask, new_mask);
			else
				cpumask_andnot(&avail_cpus, cpu_valid_mask, cpu_pause_mask);


			*dest_cpu = cpumask_any_and_distribute(&avail_cpus, cpu_valid_mask);


			cpumask_copy(&valid_mask, cpu_valid_mask);
			cpumask_copy(&new, new_mask);

			trace_sched_set_cpus_allowed(p, dest_cpu, &new, &valid_mask,
							cpu_pause_mask);
		} else
			*dest_cpu = best_cpu;

	}
}

static void hook_rvh_rto_next_cpu(void __always_unused *data,
			int rto_cpu, struct cpumask *rto_mask, int *cpu)
{
	cpumask_t avail_cpus;

	if (cpu_paused(*cpu)) {
		cpumask_andnot(&avail_cpus, rto_mask, cpu_pause_mask);
		*cpu = cpumask_next(rto_cpu, &avail_cpus);
	}
}

static void hook_rvh_get_nohz_timer_target(void __always_unused *data,
					int *cpu, bool *done)
{
	struct root_domain *rd = cpu_rq(smp_processor_id())->rd;
	struct perf_domain *pd;
	int i, default_cpu = -1;
	const struct cpumask *hk_mask;
	int no_pau_idle = -1, no_pau = -1, on_hk_cpu = -1, on_cpu = -1;

	*done = true;

	/* 1. Choose this cpu & non-pause & hk_mask & non-idle */
	if (housekeeping_cpu(*cpu, HK_TYPE_TIMER) && !cpu_paused(*cpu)) {
		/*
		 * Use available_idle_cpu() instead of idle_cpu().
		 * Need to pay attention to the difference between
		 * available_idle_cpu() and idle_cpu() when migration.
		 */
		if (!available_idle_cpu(*cpu))
			return;

		/* Keep default_cpu = this cpu & non-pause & hk_mask */
		default_cpu = *cpu;
	}

	hk_mask = housekeeping_cpumask(HK_TYPE_TIMER);

	rcu_read_lock();
	pd = rcu_dereference(rd->pd);
	if (!pd)
		goto unlock;

	/* 2. Choose same gear of this cpu & non-pause & hk_mask & non-idle */
	for (; pd; pd = pd->next) {
		if (!cpumask_test_cpu(*cpu, perf_domain_span(pd)))
			continue;

		for_each_cpu_and(i, perf_domain_span(pd), hk_mask) {
			if (*cpu == i)
				continue;

			if (!available_idle_cpu(i) && !cpu_paused(i)) {
				*cpu = i;
				goto unlock;
			}
		}
	}

	/* this cpu is paused, choose other cpu */
	if (default_cpu == -1) {
		for_each_cpu_and(i, cpu_online_mask, hk_mask) {
			if (!cpu_paused(i)) {
				if (no_pau == -1)
					no_pau = i;

				if (!available_idle_cpu(i) && (no_pau_idle == -1))
					no_pau_idle = i;
			}
		}

		/* 4. Choose online & hk_mask & non-pause & non-idle first CPU */
		if (no_pau_idle >= 0) {
			*cpu = no_pau_idle;
			goto unlock;
		}

		/* 5. Choose online & hk_mask & non-pause first CPU */
		if (no_pau >= 0) {
			*cpu = no_pau;
			goto unlock;
		}

		/* 6. Choose online & hk_mask */
		on_hk_cpu = cpumask_any_and(cpu_online_mask, hk_mask);
		if (on_hk_cpu < nr_cpu_ids) {
			*cpu = on_hk_cpu;
			goto unlock;
		}

		/* 7. Choose online */
		on_cpu = cpumask_any(cpu_online_mask);
		if (on_cpu < nr_cpu_ids) {
			*cpu = on_cpu;
			goto unlock;
		}
	}

	/* 3. Choose this_cpu & non-pause & hk_mask */
	*cpu = default_cpu;
unlock:
	rcu_read_unlock();
}

static void hook_rvh_can_migrate_task(void __always_unused *data,
				struct task_struct *p, int dst_cpu,
				int *can_migrate)
{
	if (cpu_paused(dst_cpu))
		*can_migrate = false;

}

static void hook_rvh_find_busiest_queue(void *data, int dst_cpu, struct sched_group *group,
			struct cpumask *env_cpus, struct rq **busiest,
			int *done)
{
	if (cpu_paused(dst_cpu))
		*done = 1;
}

static void hook_rvh_find_new_ilb(void *data, struct cpumask *nohz_idle_cpus_mask, int *ilb)
{
	int cpu;
	const struct cpumask *hk_mask;

	hk_mask = housekeeping_cpumask(HK_TYPE_MISC);

	for_each_cpu_and(cpu, nohz_idle_cpus_mask, hk_mask) {

		if (cpu == smp_processor_id())
			continue;

		if (cpu_paused(cpu))
			continue;

		if (available_idle_cpu(cpu)) {
			*ilb = cpu;
			return;
		}
	}

	*ilb = nr_cpu_ids;
}

void sched_pause_init(void)
{
	struct sched_param param = { .sched_priority = MAX_RT_PRIO-1 };

	pause_drain_thread = kthread_run(try_drain_rqs, &drain_data, "pause_drain_rqs");
	if (IS_ERR(pause_drain_thread)) {
		printk_deferred("Error creating pause_drain_rqs\n");
		return;
	}

	sched_setscheduler_nocheck(pause_drain_thread, SCHED_FIFO, &param);

	register_trace_android_rvh_is_cpu_allowed(hook_rvh_is_cpus_allowed, NULL);
	register_trace_android_rvh_set_cpus_allowed_by_task(
				hook_rvh_set_cpus_allowed_by_task, NULL);
	register_trace_android_rvh_rto_next_cpu(
				hook_rvh_rto_next_cpu, NULL);
	register_trace_android_rvh_get_nohz_timer_target(
				hook_rvh_get_nohz_timer_target,	NULL);
	register_trace_android_rvh_can_migrate_task(hook_rvh_can_migrate_task, NULL);
	register_trace_android_rvh_find_busiest_queue(hook_rvh_find_busiest_queue, NULL);
	register_trace_android_rvh_find_new_ilb(hook_rvh_find_new_ilb, NULL);
}

static ssize_t show_sched_core_pause_info(struct kobject *kobj,
					struct kobj_attribute *attr,
					char *buf)
{
	int cpu, len;
	unsigned long flags;

	len = sysfs_emit(buf, "cpu_pause_mask=0x%lx\n", __cpu_pause_mask.bits[0]);
	for_each_possible_cpu(cpu) {
		struct pause_cpu_drain state;
		bool pending;
		unsigned long delay, now;

		raw_spin_lock_irqsave(&drain_pending_lock, flags);
		state = drain_data.cpu[cpu];
		pending = cpumask_test_cpu(cpu, &drain_data.cpus_to_drain);
		now = jiffies;
		delay = pending && time_after(state.next_retry, now) ?
			state.next_retry - now : 0;
		raw_spin_unlock_irqrestore(&drain_pending_lock, flags);

		if (len >= PAGE_SIZE - 1)
			break;
		len += sysfs_emit_at(buf, len,
			"cpu%d gen=%llu pending=%u ret=%d retry=%u delay_jiffies=%lu picks=%u retries=%u moved=%u percpu=%u pinned=%u budget=%u\n",
			cpu, (unsigned long long)state.generation, pending,
			state.last_result, state.retry_step, delay,
			state.last.selections, state.last.retries,
			state.last.migrated, state.last.percpu,
			state.last.pinned, state.last.budget_exhausted);
	}

	return len;
}

struct kobj_attribute sched_core_pause_info_attr =
__ATTR(sched_core_pause_info, 0400, show_sched_core_pause_info, NULL);

#endif /* CONFIG_HOTPLUG_CPU */
