/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_SPI_MEDIATEK_H
#define _LINUX_SPI_MEDIATEK_H

struct spi_device;

void mtk_spi_set_autosuspend_delay(struct spi_device *spi, int delay_ms);
void mt_spi_disable_master_clk(struct spi_device *spi);
void mt_spi_enable_master_clk(struct spi_device *spi);

#endif /* _LINUX_SPI_MEDIATEK_H */
