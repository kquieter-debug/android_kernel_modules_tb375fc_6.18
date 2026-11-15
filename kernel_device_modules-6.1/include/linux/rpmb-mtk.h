/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_RPMB_MTK_H
#define _LINUX_RPMB_MTK_H

#include <linux/types.h>

struct rpmb_dev;

u16 rpmb_get_rw_size(struct rpmb_dev *rdev);

#endif /* _LINUX_RPMB_MTK_H */
