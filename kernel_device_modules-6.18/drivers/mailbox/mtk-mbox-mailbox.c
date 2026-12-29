// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2021 MediaTek Inc.
 */
#define MBOX_TIMESTAMP

#include <linux/kernel.h>
#include <linux/of_device.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/mailbox_controller.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/of_fdt.h>
#ifdef CONFIG_TB375FC_KMSG_TAIL
#include <linux/cpumask.h>
#include <linux/irq.h>
#endif
#ifdef CONFIG_OF_RESERVED_MEM
#include <linux/of_reserved_mem.h>
#endif
#ifdef CONFIG_MTK_SCMI_TIMEOUT_HOOK
#include <trace/hooks/scmi.h>
#endif

#ifdef MBOX_TIMESTAMP
#include <asm/arch_timer.h>
#define FIXED_MBOX_SIZE		128
#define T_SEND_OFFSET_H		(FIXED_MBOX_SIZE - 16)
#define T_SEND_OFFSET_L		(FIXED_MBOX_SIZE - 12)
#define T_IRQ_OFFSET_H		(FIXED_MBOX_SIZE - 8)
#define T_IRQ_OFFSET_L		(FIXED_MBOX_SIZE - 4)
#endif

/* for secure mode*/
#include <linux/arm-smccc.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>

enum mtk_tinysys_sspm_kernel_op {
	MTK_TINYSYS_SSPM_KERNEL_OP_MBOX_CLEAR = 0,
	MTK_TINYSYS_SSPM_KERNEL_OP_NUM,
};

static unsigned int secure_mbox_clr_support;

#define INTR_SET_OFS	0x0
#define INTR_CLR_OFS	0x4

#define MBOX_CHANS	2
#define MBOX_DEBUG	0


struct mhu_link {
	unsigned int irq; /* GIC irq */
	void __iomem *tx_reg;
	void __iomem *rx_reg;
#ifdef MBOX_TIMESTAMP
	void __iomem *shmem;
	resource_size_t shmem_size;
#endif
	unsigned int mbox_irq; /* for secure mode*/
#ifdef CONFIG_TB375FC_KMSG_TAIL
	atomic_t interrupts;
	atomic_t sends;
	bool startup_logged;
	bool shutdown_logged;
#endif
};

struct mtk_mbu {
	void __iomem *base;
	struct mhu_link mlink[MBOX_CHANS];
	struct mbox_chan chan[MBOX_CHANS];
	struct mbox_controller mbox;
};

#ifdef CONFIG_TB375FC_KMSG_TAIL
static void tinysys_mbox_snapshot(struct mhu_link *mlink, const char *phase)
{
	struct irq_data *data = irq_get_irq_data(mlink->irq);
	const char *chip_name = "unavailable";
	cpumask_t affinity;
	bool pending = false, active = false, masked = false;
	int pending_ret, active_ret, masked_ret;
	long hwirq = -1;
	u32 set, clr;

	cpumask_clear(&affinity);
	if (data) {
		struct irq_chip *chip = irq_data_get_irq_chip(data);
		const struct cpumask *mask;

		hwirq = irqd_to_hwirq(data);
		if (chip && chip->name)
			chip_name = chip->name;
		mask = irq_data_get_effective_affinity_mask(data);
		if (mask)
			cpumask_copy(&affinity, mask);
	}

	/* Best-effort samples: affinity and IRQ state may change between reads. */
	set = readl_relaxed(mlink->tx_reg + INTR_SET_OFS);
	clr = readl_relaxed(mlink->rx_reg + INTR_CLR_OFS);
	pending_ret = irq_get_irqchip_state(mlink->irq, IRQCHIP_STATE_PENDING, &pending);
	active_ret = irq_get_irqchip_state(mlink->irq, IRQCHIP_STATE_ACTIVE, &active);
	masked_ret = irq_get_irqchip_state(mlink->irq, IRQCHIP_STATE_MASKED, &masked);

	pr_info("TB375FC-MBOX3 %s ch=%u irq=%u hwirq=%ld chip=%s set=%08x clr=%08x pending=%d pending_ret=%d active=%d active_ret=%d masked=%d masked_ret=%d affinity=%*pbl sends=%d irqs=%d\n",
		phase, mlink->mbox_irq, mlink->irq, hwirq, chip_name, set, clr,
		pending_ret ? -1 : pending, pending_ret,
		active_ret ? -1 : active, active_ret,
		masked_ret ? -1 : masked, masked_ret,
		cpumask_pr_args(&affinity), atomic_read(&mlink->sends),
		atomic_read(&mlink->interrupts));
}
#endif

/* for secure mode */
static inline uint64_t sspm_do_mbox_clear(unsigned int mbox_irq)
{
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_SIP_TINYSYS_SSPM_CONTROL,
			MTK_TINYSYS_SSPM_KERNEL_OP_MBOX_CLEAR,
			mbox_irq, 0, 0, 0, 0, 0, &res);

	return res.a0;
}

static irqreturn_t tinysys_mbox_rx_interrupt(int irq, void *p)
{
	struct mbox_chan *chan = p;
	struct mhu_link *mlink = chan->con_priv;
	u64 clear_ret __maybe_unused = 0;
#ifdef CONFIG_TB375FC_KMSG_TAIL
	int count = atomic_inc_return(&mlink->interrupts);
#endif
	u32 val;
#ifdef MBOX_TIMESTAMP
	u64 tv;

	tv = __arch_counter_get_cntvct();
	writel_relaxed((u32)((tv & 0xFFFFFFFF00000000LL) >> 32), mlink->shmem + T_IRQ_OFFSET_H);
	writel_relaxed((u32)(tv & 0xFFFFFFFFLL), mlink->shmem + T_IRQ_OFFSET_L);
#endif

	val = readl_relaxed(mlink->rx_reg + INTR_CLR_OFS);
#ifdef CONFIG_TB375FC_KMSG_TAIL
	if (count > 0 && count <= 4)
		pr_info("TB375FC-SCMI2 before-clear irq=%d ch=%u count=%d val=%x secure=%u\n",
			irq, mlink->mbox_irq, count, val, secure_mbox_clr_support);
#endif
#if MBOX_DEBUG
	dev_notice(chan->mbox->dev,
	           "[scmi] tinysys_mbox_rx_interrupt chan:%px txdone_method:%x\n",
	           chan, chan->txdone_method);
#endif
	/* for secure mode */
	if (val) {
		if (secure_mbox_clr_support)
			clear_ret = sspm_do_mbox_clear(mlink->mbox_irq);
		else
			writel_relaxed(1, mlink->rx_reg + INTR_CLR_OFS);
	}
#ifdef CONFIG_TB375FC_KMSG_TAIL
	if (count > 0 && count <= 4)
		pr_info("TB375FC-SCMI2 after-clear irq=%d ch=%u count=%d val=%x clear=%llx\n",
			irq, mlink->mbox_irq, count, val, clear_ret);
#endif
	if (!val)
		return IRQ_NONE;

	mbox_chan_received_data(chan, (void *)&val);

	return IRQ_HANDLED;
}

static bool tinysys_mbox_last_tx_done(struct mbox_chan *chan)
{
	struct mhu_link *mlink = chan->con_priv;
	u32 val = readl_relaxed(mlink->tx_reg + INTR_SET_OFS);

#if MBOX_DEBUG
	if (val == 0)
		dev_notice(chan->mbox->dev, "[scmi] last_tx_done\n");
#endif
	return (val == 0);
}

static int tinysys_mbox_send_data(struct mbox_chan *chan, void *data)
{
	struct mhu_link *mlink = chan->con_priv;
#ifdef MBOX_TIMESTAMP
	u64 tv;
#endif
#if MBOX_DEBUG
	u32 *arg = data;

	dev_notice(chan->mbox->dev, "[scmi] send_data %x\n", *arg);
#endif
	smp_mb();
#ifdef MBOX_TIMESTAMP
	tv = __arch_counter_get_cntvct();
	writel_relaxed((u32)((tv & 0xFFFFFFFF00000000LL) >> 32), mlink->shmem + T_SEND_OFFSET_H);
	writel_relaxed((u32)(tv & 0xFFFFFFFFLL), mlink->shmem + T_SEND_OFFSET_L);
#endif
	writel_relaxed(1, mlink->tx_reg + INTR_SET_OFS);
#ifdef CONFIG_TB375FC_KMSG_TAIL
	if (atomic_inc_return(&mlink->sends) <= 4)
		pr_info("TB375FC-SCMI1 doorbell ch=%u n=%d irqs=%d\n",
			mlink->mbox_irq, atomic_read(&mlink->sends),
			atomic_read(&mlink->interrupts));
#endif

	return 0;
}
#ifdef CONFIG_MTK_SCMI_TIMEOUT_HOOK
static void scmi_timeout_set(void *ignore, int *timeout)
{
	int rx_timeout = msecs_to_jiffies(2000);
	*timeout = rx_timeout;
}
#endif
static int tinysys_mbox_startup(struct mbox_chan *chan)
{
	struct mhu_link *mlink = chan->con_priv;
	int ret;

	ret = request_irq(mlink->irq, tinysys_mbox_rx_interrupt,
			  IRQF_NO_SUSPEND | IRQF_TRIGGER_NONE, "mtk_tinysys_mbox", chan);
	if (ret) {
		dev_notice(chan->mbox->dev,
			"Unable to acquire IRQ %d\n", mlink->irq);
		return ret;
	}
#ifdef CONFIG_TB375FC_KMSG_TAIL
	if (!mlink->startup_logged) {
		mlink->startup_logged = true;
		tinysys_mbox_snapshot(mlink, "startup");
	}
#endif
	return 0;
}

static void tinysys_mbox_shutdown(struct mbox_chan *chan)
{
	struct mhu_link *mlink = chan->con_priv;

#ifdef CONFIG_TB375FC_KMSG_TAIL
	if (mlink->startup_logged && !mlink->shutdown_logged) {
		mlink->shutdown_logged = true;
		tinysys_mbox_snapshot(mlink, "shutdown-before-free");
	}
#endif
	free_irq(mlink->irq, chan);
#ifdef CONFIG_TB375FC_KMSG_TAIL
	pr_info("TB375FC-SCMI1 shutdown ch=%u irq=%u sends=%d irqs=%d\n",
		mlink->mbox_irq, mlink->irq, atomic_read(&mlink->sends),
		atomic_read(&mlink->interrupts));
#endif
}

static const struct mbox_chan_ops tinysys_mbox_chan_ops = {
	.send_data = tinysys_mbox_send_data,
	.startup = tinysys_mbox_startup,
	.shutdown = tinysys_mbox_shutdown,
	.last_tx_done = tinysys_mbox_last_tx_done,
};

static int tinysys_mbox_probe(struct platform_device *pdev)
{
	int err, i;
	int secure_ret; /* for secure mode */
	struct mtk_mbu *mbu;
	struct device *dev = &pdev->dev;
	struct resource *res;
	struct tinysys_mbox_plat *plat_data;
#ifdef MBOX_TIMESTAMP
	struct device_node *shmem;
	struct resource shmem_res;
	resource_size_t size;
#endif
#ifdef CONFIG_MTK_SCMI_TIMEOUT_HOOK
	int ret;
#endif

	/* Allocate memory for device */
	mbu = devm_kzalloc(dev, sizeof(*mbu), GFP_KERNEL);
	if (!mbu)
		return -ENOMEM;
#ifdef CONFIG_MTK_SCMI_TIMEOUT_HOOK
	/* register tracepoint of scmi mailbox rx timeout */
	ret = register_trace_android_vh_scmi_timeout_sync(scmi_timeout_set, NULL);
	if (ret) {
		dev_notice(dev, "scmi register hooks fail");
		return ret;
	}
#endif
	for (i = 0; i < MBOX_CHANS; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		mbu->base = devm_ioremap_resource(dev, res);

		if (IS_ERR(mbu->base)) {
			dev_notice(dev, "failed to ioremap mbu");
			return PTR_ERR(mbu->base);
		}
#ifdef MBOX_TIMESTAMP
		shmem = of_parse_phandle(dev->of_node, "shmem", i);
		err  = of_address_to_resource(shmem, 0, &shmem_res);
		of_node_put(shmem);
		if (err) {
			dev_err(dev, "failed to get scmi profile memory\n");
			return err;
		}
		size = resource_size(&shmem_res);
		mbu->mlink[i].shmem = devm_ioremap(dev, shmem_res.start, size);
		mbu->mlink[i].shmem_size = size;
#endif
		mbu->chan[i].con_priv = &mbu->mlink[i];

		mbu->mlink[i].irq = platform_get_irq(pdev, i);
		if (!mbu->mlink[i].irq)
			dev_notice(dev, "failed to get irq");

		mbu->mlink[i].mbox_irq = i; /* for secure mode*/
		mbu->mlink[i].rx_reg = mbu->base;
		mbu->mlink[i].tx_reg = mbu->base;
	}

	/* for secure mode*/
	secure_ret = of_property_read_u32(pdev->dev.of_node,
		"secure-sspm-mbox-clr", &secure_mbox_clr_support);

	if ((!secure_ret) && secure_mbox_clr_support) {
		pr_notice("[scmi] secure-sspm-mbox-clr support, secure_mbox_clr_support: %d\n",
			secure_mbox_clr_support);
	} else {
		pr_notice("[scmi] secure-sspm-mbox-clr not support\n");
	}

	plat_data = (struct tinysys_mbox_plat *)of_device_get_match_data(dev);
	if (!plat_data) {
		dev_notice(dev, "failed to get match data\n");
		return -EINVAL;
	}

	mbu->mbox.dev = dev;
	mbu->mbox.chans = &mbu->chan[0];
	mbu->mbox.num_chans = MBOX_CHANS;
	mbu->mbox.ops = &tinysys_mbox_chan_ops;
	mbu->mbox.txdone_irq = false;
	mbu->mbox.txdone_poll = true;
	mbu->mbox.txpoll_period = 1;

	platform_set_drvdata(pdev, mbu);

	err = devm_mbox_controller_register(dev, &mbu->mbox);
	if (err) {
		dev_notice(dev, "Failed to register mailboxes %d\n", err);
		return err;
	}

	dev_info(dev, "MTK MBOX Mailbox registered\n");

	return 0;
}



struct tinysys_mbox_plat {
	u32 thread_nr;
	u32 bfs;
};

static const struct tinysys_mbox_plat tinysys_mbox_plat_v1 = {.thread_nr = 1, .bfs = 64};

static const struct of_device_id tinysys_mbox_of_ids[] = {
	{.compatible = "mediatek,tinysys_mbox", .data = (void *)&tinysys_mbox_plat_v1},
	{}
};

static void tinysys_mbox_remove(struct platform_device *pdev)
{
#ifdef CONFIG_MTK_SCMI_TIMEOUT_HOOK
	unregister_trace_android_vh_scmi_timeout_sync(scmi_timeout_set, NULL);
#endif
}

static struct platform_driver tinysys_mbox_drv = {
	.probe = tinysys_mbox_probe,
	.remove = tinysys_mbox_remove,
	.driver = {
		.name = "mtk_tinysys_mbox",
		.of_match_table = tinysys_mbox_of_ids,
	}
};
static __init int mtk_tinysys_mbox_driver(void)
{
	u32 err = 0;

	err = platform_driver_register(&tinysys_mbox_drv);
	if (err) {
		pr_notice("mtk_tinysys_mbox_driver failed:%d", err);
		return err;
	}
	return 0;
}

module_init(mtk_tinysys_mbox_driver);
MODULE_LICENSE("GPL v2");

