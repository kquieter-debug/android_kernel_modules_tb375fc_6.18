// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2021 MediaTek Inc.
 */

#include "helper.h"

DEBUG_SET_LEVEL(DEBUG_LEVEL_ERR);

/* Handles whose destruction failed before they could enter the PFN tree. */
static LIST_HEAD(mkp_orphan_handles);

static bool mapping_overlaps(const struct mkp_rb_node *data,
			     unsigned long addr, unsigned int size)
{
	return data->vaddr < addr + size && addr < data->vaddr + data->size;
}

static void quarantine_mapping(struct mkp_rb_node *data, unsigned long addr,
			       unsigned int size, int err)
{
	data->quarantine_base = addr;
	data->quarantine_size = size;
	if (!data->quarantine_error)
		data->quarantine_error = err;
	pr_err("MKP: quarantine %px size %u mapping %px phys %pa size %pa handle %u policy %u state %u error %d\n",
	       (void *)addr, size, (void *)data->vaddr,
	       &data->addr, &data->size, data->handle, data->policy,
	       data->release_state, data->quarantine_error);
}

static void destroy_untracked_handle(struct mkp_rb_node *data)
{
	unsigned long flags;
	int err;

	err = mkp_destroy_handle(data->policy, data->handle);
	if (!err) {
		kfree(data);
		return;
	}

	write_lock_irqsave(&mkp_rbtree_rwlock, flags);
	quarantine_mapping(data, data->vaddr, data->size, err);
	list_add_tail(&data->quarantine_link, &mkp_orphan_handles);
	write_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
}

int is_vmalloc_or_module_addr(const void *x)
{
	/*
	 * ARM, x86-64 and sparc64 put modules in a special place,
	 * and fall back on vmalloc() if that fails. Others
	 * just put it in the vmalloc space.
	 */
#if IS_ENABLED(CONFIG_MODULES) && defined(MODULES_VADDR)
	unsigned long addr = (unsigned long)x;

	if (addr >= MODULES_VADDR && addr < MODULES_END)
		return 1;
#endif
	return is_vmalloc_addr(x);
}

static int call_helper(enum helper_ops ops, uint32_t policy, uint32_t handle)
{
	int ret = -1;

	switch (ops) {
	case HELPER_MAPPING_RO:
		ret = mkp_set_mapping_ro(policy, handle);
		break;
	case HELPER_MAPPING_RW:
		ret = mkp_set_mapping_rw(policy, handle);
		break;
	case HELPER_MAPPING_NX:
		ret = mkp_set_mapping_nx(policy, handle);
		break;
	case HELPER_MAPPING_X:
		ret = mkp_set_mapping_x(policy, handle);
		break;
	case HELPER_CLEAR_MAPPING:
		ret = mkp_clear_mapping(policy, handle);
		break;
	default:
		pr_info("%s: ops:%d is not available!\n", __func__, ops);
		break;
	}

	return ret;
}

int mkp_set_mapping_xxx_helper(unsigned long addr, int nr_pages, uint32_t policy,
		enum helper_ops ops)
{
	struct mkp_rb_node *data = NULL, *found = NULL, *quarantined;
	int ret = 0;
	uint32_t handle = 0;

	if (is_vmalloc_or_module_addr((void *)addr)) {
		int i;
		unsigned long pfn_cur = 0, pfn_next = 0;
		unsigned long start_pfn = 0, count = 1;
		phys_addr_t phys_addr = 0;
		unsigned long flags;

		for (i = 0; i < nr_pages; i++) {
			pfn_cur = vmalloc_to_pfn((void *)(addr+i*PAGE_SIZE));
			if (start_pfn == 0)
				start_pfn = pfn_cur;
			phys_addr = start_pfn << PAGE_SHIFT;
			read_lock_irqsave(&mkp_rbtree_rwlock, flags);
			list_for_each_entry(quarantined, &mkp_orphan_handles, quarantine_link) {
				if (mapping_overlaps(quarantined, addr, nr_pages * PAGE_SIZE)) {
					read_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
					return -EBUSY;
				}
			}
			found = mkp_rbtree_search(&mkp_rbtree, phys_addr);
			if (found != NULL) {
				if (found->addr == 0 && found->size == 0) {
					start_pfn = 0; count = 1;
					read_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
					continue;
				}
				if (found->policy != policy || found->quarantine_error) {
					read_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
					return -EBUSY;
				}
				i = i + ((found->size) >> PAGE_SHIFT)-1;
				start_pfn = 0; count = 1;
				handle = found->handle;
				ret = call_helper(ops, policy, handle);
				if (ret == -1) {
					MKP_WARN("%s:%d: policy: %u, Set memory fail\n",
						__func__, __LINE__, policy);
				}
				read_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
			} else {
				read_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
				if (i != nr_pages-1) { // not last two pages
					// check pfn_next is contiguous with pfn_cur
					pfn_next = vmalloc_to_pfn((void *)(addr+(i+1)*PAGE_SIZE));
					if (pfn_next == pfn_cur+1) {
						count++;
						continue;
					}
				}
				data = kzalloc(sizeof(struct mkp_rb_node), GFP_ATOMIC);
				if (data == NULL) {
					start_pfn = 0; count = 1;
					continue;
				}

				phys_addr = start_pfn << PAGE_SHIFT;
				handle = mkp_create_handle(policy, (unsigned long)phys_addr,
					count*PAGE_SIZE);
				if (handle == 0) {
					MKP_WARN("%s:%d: policy: %u,Create handle fail\n",
						__func__, __LINE__, policy);
					kfree(data);
					start_pfn = 0; count = 1;
					continue;
				}
				data->addr = phys_addr;
				data->size = count*PAGE_SIZE;
				data->handle = handle;
				data->policy = policy;
				data->vaddr = addr + (i - count + 1) * PAGE_SIZE;
				ret = call_helper(ops, policy, handle);
				if (ret == -1) {
					destroy_untracked_handle(data);
					start_pfn = 0; count = 1;
					continue;
				}
				write_lock_irqsave(&mkp_rbtree_rwlock, flags);
				ret = mkp_rbtree_insert(&mkp_rbtree, data);
				write_unlock_irqrestore(&mkp_rbtree_rwlock, flags);
				if (ret)
					destroy_untracked_handle(data);
				start_pfn = 0; count = 1;
			}
		}
	}
	return ret;
}

/*
 * Called before execmem can overwrite or reuse the allocation. Only release
 * existing handles: unprotected/skip-list modules and MKP init memory must
 * not acquire DRV handles on their way out. Keep every node until the whole
 * segment succeeds, so even partial HVC success has a persistent record.
 */
bool mkp_release_module_memory(unsigned long addr, unsigned int size)
{
	struct rb_node *node, *next;
	struct mkp_rb_node *data;
	unsigned long flags;
	int err = 0;

	write_lock_irqsave(&mkp_rbtree_rwlock, flags);
	list_for_each_entry(data, &mkp_orphan_handles, quarantine_link) {
		if (mapping_overlaps(data, addr, size)) {
			err = data->quarantine_error;
			goto finish;
		}
	}
	for (node = rb_first(&mkp_rbtree); node; node = rb_next(node)) {
		data = rb_entry(node, struct mkp_rb_node, rb_node);
		if (!mapping_overlaps(data, addr, size))
			continue;
		if (data->quarantine_error)
			err = data->quarantine_error;
		else if (data->vaddr < addr || data->vaddr + data->size > addr + size)
			err = -ERANGE;
		else if (data->policy != MKP_POLICY_DRV)
			/* MKP's permanent handles must never be downgraded. */
			err = -EPERM;
		if (err)
			goto finish;
	}

	for (node = rb_first(&mkp_rbtree); node; node = rb_next(node)) {
		data = rb_entry(node, struct mkp_rb_node, rb_node);
		if (!mapping_overlaps(data, addr, size))
			continue;

		/* Remove execute permission before granting write permission. */
		err = mkp_set_mapping_nx(data->policy, data->handle);
		if (err)
			goto finish;
		data->release_state = MKP_MAPPING_NX;
		err = mkp_set_mapping_rw(data->policy, data->handle);
		if (err)
			goto finish;
		data->release_state = MKP_MAPPING_RW;
		err = mkp_destroy_handle(data->policy, data->handle);
		if (err)
			goto finish;
		data->release_state = MKP_MAPPING_DESTROYED;
	}

finish:
	list_for_each_entry(data, &mkp_orphan_handles, quarantine_link) {
		if (mapping_overlaps(data, addr, size))
			quarantine_mapping(data, addr, size, err);
	}
	for (node = rb_first(&mkp_rbtree); node; node = next) {
		next = rb_next(node);
		data = rb_entry(node, struct mkp_rb_node, rb_node);
		if (!mapping_overlaps(data, addr, size))
			continue;
		if (err) {
			quarantine_mapping(data, addr, size, err);
		} else {
			rb_erase(node, &mkp_rbtree);
			kfree(data);
		}
	}
	write_unlock_irqrestore(&mkp_rbtree_rwlock, flags);

	return !err;
}
