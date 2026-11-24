/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_MEDIATEK_RPMB_H
#define _LINUX_MEDIATEK_RPMB_H

/* Keep the legacy MediaTek core and its callers on the same P1 ABI. */
#ifdef MTK_RPMB_P1
#define rpmb_dev_get			mtk_p1_rpmb_dev_get
#define rpmb_dev_put			mtk_p1_rpmb_dev_put
#define rpmb_dev_find_by_device		mtk_p1_rpmb_dev_find_by_device
#define rpmb_dev_get_by_type		mtk_p1_rpmb_dev_get_by_type
#define rpmb_dev_register		mtk_p1_rpmb_dev_register
#define rpmb_dev_find_device		mtk_p1_rpmb_dev_find_device
#define rpmb_dev_unregister		mtk_p1_rpmb_dev_unregister
#define rpmb_cmd_seq			mtk_p1_rpmb_cmd_seq
#define rpmb_cmd_req			mtk_p1_rpmb_cmd_req
#define rpmb_get_rw_size		mtk_p1_rpmb_get_rw_size
#define rpmb_class			mtk_p1_rpmb_class
#endif

/* Quoted include selects the vendor header, not common's linux/rpmb.h. */
#include "rpmb.h"
#ifndef _MTK_LEGACY_RPMB_ABI
#error "MediaTek RPMB cannot use the common RPMB header"
#endif

#endif /* _LINUX_MEDIATEK_RPMB_H */
