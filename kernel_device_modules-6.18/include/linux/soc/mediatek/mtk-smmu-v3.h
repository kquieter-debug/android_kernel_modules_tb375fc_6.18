/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_SOC_MEDIATEK_MTK_SMMU_V3_H
#define _LINUX_SOC_MEDIATEK_MTK_SMMU_V3_H

#include <linux/errno.h>
#include <linux/kconfig.h>
#include <linux/types.h>

struct device;

#if IS_ENABLED(CONFIG_DEVICE_MODULES_ARM_SMMU_V3)
int mtk_smmu_set_bypass_s1(struct device *dev, bool enable);
#else
static inline int mtk_smmu_set_bypass_s1(struct device *dev, bool enable)
{
	return -ENODEV;
}
#endif

#endif
