// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2014-2015 MediaTek Inc.
 * Author: Chaotian.Jing <chaotian.jing@mediatek.com>
 */

#include <linux/module.h>
#include <linux/blkdev.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/file.h>
#include <linux/fs.h>
#include <linux/major.h>
#include <linux/printk.h>
#include <linux/types.h>
#include <linux/xarray.h>

#define MAX_WP_GROUPS	4
struct wp_info {
	sector_t args[2 * MAX_WP_GROUPS];
	unsigned int nargs;
};

static int wp_boot1;
static int wp_boot2;
static struct wp_info wp_user;

static void set_ro_on_bdev(dev_t dev)
{
	struct file *bdev_file;

	bdev_file = bdev_file_open_by_dev(dev, BLK_OPEN_READ, NULL, NULL);
	if (IS_ERR(bdev_file)) {
		pr_info("[mtk-wp]failed to get bdev(%d,%d)\n", MAJOR(dev), MINOR(dev));
		return;
	}

	bdev_set_flag(file_bdev(bdev_file), BD_READ_ONLY);

	fput(bdev_file);
}

static void set_ro_on_parts(dev_t devt, struct wp_info *info)
{
	struct block_device *bdev, *part;
	struct file *bdev_file;
	struct gendisk *disk;
	unsigned long idx;
	sector_t part_start, part_end;
	sector_t wp_start, wp_end;
	int i;

	bdev_file = bdev_file_open_by_dev(devt, BLK_OPEN_READ, NULL, NULL);
	if (IS_ERR(bdev_file)) {
		pr_info("[mtk-wp]failed to get bdev(%d,%d)\n", MAJOR(devt), MINOR(devt));
		return;
	}
	bdev = file_bdev(bdev_file);

	disk = bdev->bd_disk;

	rcu_read_lock();
	xa_for_each(&disk->part_tbl, idx, part) {
		if (!bdev_is_partition(part))
			continue;

		part_start = part->bd_start_sect;
		part_end = part->bd_start_sect + bdev_nr_sectors(part);

		for (i = 0; i < info->nargs - 1; i = i + 2) {
			wp_start = info->args[i];
			wp_end = wp_start + info->args[i + 1];
			if (part_start >= wp_start && part_end <= wp_end) {
				bdev_set_flag(part, BD_READ_ONLY);
				break;
			}
		}
	}
	rcu_read_unlock();

	fput(bdev_file);
}

#define MAX_RETRIES			10
#define NUM_WHOLE_BDEVS		4

static dev_t find_whole_bdev(const char *name, int start_minor, int *perdev_minors)
{
	dev_t devt = MKDEV(0, 0);
	struct block_device *bdev = NULL;
	struct file *bdev_file;
	char dev_name[BDEVNAME_SIZE];
	int minor = start_minor;
	int retries = 0;

	do {

retry:
		bdev_file = bdev_file_open_by_dev(MKDEV(MMC_BLOCK_MAJOR, minor),
						  BLK_OPEN_READ, NULL, NULL);
		retries++;
		if (IS_ERR(bdev_file)) {
			if (retries >= MAX_RETRIES) {
				pr_info("[mtk-wp]failed to find bdev(%d,%d) for %s, err=%ld\n",
						MMC_BLOCK_MAJOR, minor, name, -PTR_ERR(bdev_file));
				goto exit;
			}
			msleep(50);
			goto retry;
		}
		bdev = file_bdev(bdev_file);

		snprintf(dev_name, sizeof(dev_name), "%pg", bdev);
		if (strcmp(dev_name, name)) {
			minor += bdev->bd_disk->minors;
			fput(bdev_file);
			retries = 0;
			continue;
		}

		devt = bdev->bd_dev;
		if (perdev_minors)
			*perdev_minors = bdev->bd_disk->minors;

		fput(bdev_file);
		break;
	} while (minor < NUM_WHOLE_BDEVS * bdev->bd_disk->minors);

exit:
	return devt;
}

static int __init wp_policy_init(void)
{
	dev_t devt = MKDEV(0, 0);
	int start_minor = 0;
	int perdev_minors = 0;

	if (!wp_boot1 && !wp_boot2 && !wp_user.nargs)
		return 0;

	if (wp_user.nargs) {
		devt = find_whole_bdev("mmcblk0", start_minor, &perdev_minors);
		if (!devt)
			return -1;
		set_ro_on_parts(devt, &wp_user);
	}

	if (wp_boot1) {
		start_minor = MINOR(devt) + perdev_minors;
		devt = find_whole_bdev("mmcblk0boot0", start_minor, &perdev_minors);
		if (!devt)
			return -1;
		set_ro_on_bdev(devt);
	}

	if (wp_boot2) {
		start_minor = MINOR(devt) + perdev_minors;
		devt = find_whole_bdev("mmcblk0boot1", start_minor, &perdev_minors);
		if (!devt)
			return -1;
		set_ro_on_bdev(devt);
	}

	return 0;
}
late_initcall(wp_policy_init);

static void __exit wp_policy_exit(void)
{
	pr_info("[mtk-wp]%s\n", __func__);
}
module_exit(wp_policy_exit);

module_param(wp_boot1, int, 0);
module_param(wp_boot2, int, 0);
module_param_array_named(wp_user, wp_user.args, ullong, &wp_user.nargs, 0);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek SD/MMC Card Driver for WP");
