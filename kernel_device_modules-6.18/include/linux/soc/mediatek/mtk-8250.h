/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_SOC_MEDIATEK_MTK_8250_H
#define _LINUX_SOC_MEDIATEK_MTK_8250_H

#include <linux/kconfig.h>

struct tty_struct;

int mtk8250_uart_dump(struct tty_struct *tty);
void mtk8250_uart_start_record(struct tty_struct *tty);
void mtk8250_uart_end_record(struct tty_struct *tty);

#if IS_ENABLED(CONFIG_MTK_UARTHUB)
int mtk8250_uart_hub_dump_with_tag(const char *tag);
int mtk8250_uart_hub_get_host_fw_own_status(void);
int mtk8250_uart_hub_reset_flow_ctrl(void);
int mtk8250_uart_hub_get_host_wakeup_status(void);
int mtk8250_uart_hub_dev0_set_tx_request(struct tty_struct *tty);
int mtk8250_uart_hub_dev0_set_rx_request(void);
int mtk8250_uart_hub_dev0_clear_tx_request(void);
int mtk8250_uart_hub_dev0_clear_rx_request(struct tty_struct *tty);
int mtk8250_uart_hub_get_uart_cmm_rx_count(void);
int mtk8250_uart_hub_fifo_ctrl(int ctrl);
int mtk8250_uart_hub_assert_bit_ctrl(int ctrl);
int mtk8250_uart_hub_dump(void);
int mtk8250_uart_hub_reset(void);
int mtk8250_uart_hub_register_cb(void (*irq_callback)(unsigned int err_type));
int mtk8250_uart_hub_enable_bypass_mode(int bypass);
int mtk8250_uart_hub_set_request(struct tty_struct *tty);
int mtk8250_uart_hub_clear_request(void);
int mtk8250_uart_hub_is_assert(void);
int mtk8250_uart_hub_is_ready(void);
#endif

#endif
