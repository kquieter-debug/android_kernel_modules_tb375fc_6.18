/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _MTK_SEC_HEAP_PAGE_POOL_H
#define _MTK_SEC_HEAP_PAGE_POOL_H

#include <linux/types.h>

struct mtk_sec_page_pool;
struct page;

struct mtk_sec_page_pool *mtk_sec_page_pool_create(gfp_t gfp_mask,
						  unsigned int order);
void mtk_sec_page_pool_destroy(struct mtk_sec_page_pool *pool);
struct page *mtk_sec_page_pool_alloc(struct mtk_sec_page_pool *pool);
void mtk_sec_page_pool_free(struct mtk_sec_page_pool *pool, struct page *page);
int mtk_sec_page_pool_init(void);
void mtk_sec_page_pool_register(void);
void mtk_sec_page_pool_exit(void);

#endif /* _MTK_SEC_HEAP_PAGE_POOL_H */
