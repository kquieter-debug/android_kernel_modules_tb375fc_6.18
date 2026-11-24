# SPDX-License-Identifier: GPL-2.0-only
#
# Makefile for kernel SPMI framework.
#

ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/include/
ifdef MGK_P1_ONLY
# The MPU companion is not loaded on the stock normal-boot path.
obj-$(CONFIG_DEVICE_MODULES_SPMI_MTK_PMIF)	+= spmi-mtk-pmif.o
else
obj-$(CONFIG_DEVICE_MODULES_SPMI_MTK_PMIF)	+= spmi-mtk-pmif.o spmi-mtk-mpu.o
endif
spmi-mtk-pmif-objs := spmi-mtk-pmif-core.o spmi-mtk-debug.o
