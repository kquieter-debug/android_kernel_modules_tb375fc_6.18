#ifndef _LENOVOHYPER_PRIO_H
#define _LENOVOHYPER_PRIO_H

#define HYPER_PRIO_WIDTH 10

/* Private OEM state; these are NOT architecture thread-info bits. */
enum lenovo_task_flag {
	LENOVO_ENERGY_EFFICIENT,
	LENOVO_EXPECTED_HEAVY,
	LENOVO_NO_EXTEND,
	LENOVO_DYN_PRIO,
	LENOVO_MODIFY_PI,
	LENOVO_TASK_INITIALIZED,
};

int set_hyper_prio(struct task_struct *p, unsigned int prio);
void set_cgroup_hyper_prio(struct task_struct *p);
#endif
