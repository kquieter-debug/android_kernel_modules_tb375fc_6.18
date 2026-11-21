// SPDX-License-Identifier: GPL-2.0
/*
 * DMA BUF page pool system
 *
 * Copyright (C) 2020 Linaro Ltd.
 *
 * Based on the ION page pool code
 * Copyright (C) 2011 Google, Inc.
 */

#include <linux/err.h>
#include <linux/highmem.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/sched/signal.h>
#include <linux/shrinker.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/swap.h>
#include <linux/vmstat.h>

#include "mtk_sec_heap_page_pool.h"

/* page types we track in the pool */
enum {
	POOL_LOWPAGE,      /* Clean lowmem pages */
	POOL_HIGHPAGE,     /* Clean highmem pages */

	POOL_TYPE_SIZE,
};

/**
 * struct mtk_sec_page_pool - pagepool struct
 * @count:		array of number of pages of that type in the pool
 * @items:		array of list of pages of the specific type
 * @lock:		lock protecting this struct and especially the count
 *			item list
 * @gfp_mask:		gfp_mask to use from alloc
 * @order:		order of pages in the pool
 * @list:		list node for list of pools
 *
 * Allows you to keep a pool of pre allocated pages to use
 */
struct mtk_sec_page_pool {
	unsigned long count[POOL_TYPE_SIZE];
	struct list_head items[POOL_TYPE_SIZE];
	spinlock_t lock;
	gfp_t gfp_mask;
	unsigned int order;
	struct list_head list;
};

static LIST_HEAD(pool_list);
static DEFINE_MUTEX(pool_list_lock);

static inline
struct page *mtk_sec_page_pool_alloc_pages(struct mtk_sec_page_pool *pool)
{
	if (fatal_signal_pending(current))
		return NULL;
	return alloc_pages(pool->gfp_mask, pool->order);
}

static inline void mtk_sec_page_pool_free_pages(struct mtk_sec_page_pool *pool,
					       struct page *page)
{
	__free_pages(page, pool->order);
}

static void mtk_sec_page_pool_add(struct mtk_sec_page_pool *pool, struct page *page)
{
	int index;

	if (PageHighMem(page))
		index = POOL_HIGHPAGE;
	else
		index = POOL_LOWPAGE;

	spin_lock(&pool->lock);
	list_add_tail(&page->lru, &pool->items[index]);
	pool->count[index]++;
	mod_node_page_state(page_pgdat(page), NR_KERNEL_MISC_RECLAIMABLE,
			    1 << pool->order);
	spin_unlock(&pool->lock);
}

static struct page *mtk_sec_page_pool_remove(struct mtk_sec_page_pool *pool, int index)
{
	struct page *page;

	spin_lock(&pool->lock);
	page = list_first_entry_or_null(&pool->items[index], struct page, lru);
	if (page) {
		pool->count[index]--;
		list_del(&page->lru);
		mod_node_page_state(page_pgdat(page), NR_KERNEL_MISC_RECLAIMABLE,
				    -(1 << pool->order));
	}
	spin_unlock(&pool->lock);

	return page;
}

static struct page *mtk_sec_page_pool_fetch(struct mtk_sec_page_pool *pool)
{
	struct page *page = NULL;

	page = mtk_sec_page_pool_remove(pool, POOL_HIGHPAGE);
	if (!page)
		page = mtk_sec_page_pool_remove(pool, POOL_LOWPAGE);

	return page;
}

struct page *mtk_sec_page_pool_alloc(struct mtk_sec_page_pool *pool)
{
	struct page *page = NULL;

	if (WARN_ON(!pool))
		return NULL;

	page = mtk_sec_page_pool_fetch(pool);

	if (!page)
		page = mtk_sec_page_pool_alloc_pages(pool);
	return page;
}

void mtk_sec_page_pool_free(struct mtk_sec_page_pool *pool, struct page *page)
{
	if (WARN_ON(pool->order != compound_order(page)))
		return;

	mtk_sec_page_pool_add(pool, page);
}

struct mtk_sec_page_pool *mtk_sec_page_pool_create(gfp_t gfp_mask, unsigned int order)
{
	struct mtk_sec_page_pool *pool = kmalloc(sizeof(*pool), GFP_KERNEL);
	int i;

	if (!pool)
		return ERR_PTR(-ENOMEM);

	for (i = 0; i < POOL_TYPE_SIZE; i++) {
		pool->count[i] = 0;
		INIT_LIST_HEAD(&pool->items[i]);
	}
	pool->gfp_mask = gfp_mask | __GFP_COMP;
	pool->order = order;
	spin_lock_init(&pool->lock);

	mutex_lock(&pool_list_lock);
	list_add(&pool->list, &pool_list);
	mutex_unlock(&pool_list_lock);

	return pool;
}

void mtk_sec_page_pool_destroy(struct mtk_sec_page_pool *pool)
{
	struct page *page;
	int i;

	/* Remove us from the pool list */
	mutex_lock(&pool_list_lock);
	list_del(&pool->list);
	mutex_unlock(&pool_list_lock);

	/* Free any remaining pages in the pool */
	for (i = 0; i < POOL_TYPE_SIZE; i++) {
		while ((page = mtk_sec_page_pool_remove(pool, i)))
			mtk_sec_page_pool_free_pages(pool, page);
	}

	kfree(pool);
}

static unsigned long mtk_sec_page_pool_shrink_count(struct shrinker *shrinker,
						    struct shrink_control *sc)
{
	bool high = current_is_kswapd() || (sc->gfp_mask & __GFP_HIGHMEM);
	struct mtk_sec_page_pool *pool;
	unsigned long total = 0;

	mutex_lock(&pool_list_lock);
	list_for_each_entry(pool, &pool_list, list) {
		unsigned long count;

		spin_lock(&pool->lock);
		count = pool->count[POOL_LOWPAGE];
		if (high)
			count += pool->count[POOL_HIGHPAGE];
		spin_unlock(&pool->lock);
		total += count << pool->order;
	}
	mutex_unlock(&pool_list_lock);

	return total ? total : SHRINK_EMPTY;
}

static unsigned long mtk_sec_page_pool_shrink_scan(struct shrinker *shrinker,
						   struct shrink_control *sc)
{
	struct mtk_sec_page_pool *pool;
	unsigned long freed = 0;

	mutex_lock(&pool_list_lock);
	list_for_each_entry(pool, &pool_list, list) {
		while (freed < sc->nr_to_scan) {
			struct page *page;

			/* Preserve the 6.1 lowmem-first scan order. */
			page = mtk_sec_page_pool_remove(pool, POOL_LOWPAGE);
			if (!page)
				page = mtk_sec_page_pool_remove(pool, POOL_HIGHPAGE);
			if (!page)
				break;
			mtk_sec_page_pool_free_pages(pool, page);
			freed += 1UL << pool->order;
		}
		if (freed >= sc->nr_to_scan)
			break;
	}
	mutex_unlock(&pool_list_lock);

	return freed;
}

static struct shrinker *sec_page_pool_shrinker;

int mtk_sec_page_pool_init(void)
{
	sec_page_pool_shrinker = shrinker_alloc(0, "mtk-sec-heap-page-pool");
	if (!sec_page_pool_shrinker)
		return -ENOMEM;

	sec_page_pool_shrinker->count_objects = mtk_sec_page_pool_shrink_count;
	sec_page_pool_shrinker->scan_objects = mtk_sec_page_pool_shrink_scan;

	return 0;
}

void mtk_sec_page_pool_register(void)
{
	shrinker_register(sec_page_pool_shrinker);
}

void mtk_sec_page_pool_exit(void)
{
	shrinker_free(sec_page_pool_shrinker);
}
