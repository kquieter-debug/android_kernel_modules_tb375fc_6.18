# SPDX-License-Identifier: GPL-2.0-only

ccflags-y += -I$(srctree)/drivers/dma/mediatek

obj-$(CONFIG_DEVICE_MODULES_MTK_UART_APDMA) += mtk-uart-apdma.o
# Strict P1 only needs the UART APDMA path; keep the CQDMA engine separate.
ifneq ($(MGK_P1_ONLY):$(MGK_P1_STRICT),1:1)
obj-$(CONFIG_DEVICE_MODULES_MTK_CQDMA) += mtk-cqdma.o
endif
