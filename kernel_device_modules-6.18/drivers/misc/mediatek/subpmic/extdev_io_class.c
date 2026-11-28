// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/slab.h>

#include <linux/extdev_io_class.h>

#define PREALLOC_RBUFFER_SIZE	(32)
#define PREALLOC_WBUFFER_SIZE	(1000)

static ssize_t extdev_io_show(struct device *dev,
			      struct device_attribute *attr,
			      char *buf);
static ssize_t extdev_io_store(struct device *dev,
			       struct device_attribute *attr,
			       const char *buf, size_t count);

#define EXTDEV_IO_DEVICE_ATTR(_name, _mode) 		\
{							\
	.attr = { .name = #_name, .mode = _mode },	\
	.show = extdev_io_show,				\
	.store = extdev_io_store,			\
}

static struct device_attribute extdev_io_device_attributes[] = {
	EXTDEV_IO_DEVICE_ATTR(reg, 0644),
	EXTDEV_IO_DEVICE_ATTR(size, 0644),
	EXTDEV_IO_DEVICE_ATTR(data, 0644),
	EXTDEV_IO_DEVICE_ATTR(type, 0444),
	EXTDEV_IO_DEVICE_ATTR(lock, 0644),
};

enum {
	EXTDEV_IO_DESC_REG,
	EXTDEV_IO_DESC_SIZE,
	EXTDEV_IO_DESC_DATA,
	EXTDEV_IO_DESC_TYPE,
	EXTDEV_IO_DESC_LOCK,
};

static int extdev_io_read(struct extdev_io_device *extdev, char *buf)
{
	int cnt = 0, i, ret;
	void *buffer;
	u8 *data;
	struct extdev_desc *desc = extdev->desc;

	if (extdev->data_buffer_size < extdev->size) {
		buffer = kzalloc(extdev->size, GFP_KERNEL);
		if (!buffer)
			return -ENOMEM;
		kfree(extdev->data_buffer);
		extdev->data_buffer = buffer;
		extdev->data_buffer_size = extdev->size;
	}
	/* read transfer */
	if (!desc->io_read)
		return -EPERM;
	ret = desc->io_read(desc->rmap, extdev->reg, extdev->data_buffer,
			    extdev->size);
	if (ret < 0)
		return ret;
	data = extdev->data_buffer;
	cnt = snprintf(buf + cnt, 256, "0x");
	for (i = 0; i < extdev->size; i++)
		cnt += snprintf(buf + cnt, 256, "%02x,", *(data + i));
	cnt = snprintf(buf + cnt, 256, "\n");
	return ret;
}

static int extdev_io_write(struct extdev_io_device *extdev, const char *buf_internal, ssize_t cnt)
{
	void *buffer;
	u8 *pdata;
	char buf[PREALLOC_WBUFFER_SIZE + 1], *token, *cur;
	int val_cnt = 0, ret;
	struct extdev_desc *desc = extdev->desc;

	if (cnt > PREALLOC_WBUFFER_SIZE)
		return -ENOMEM;
	memcpy(buf, buf_internal, cnt);
	buf[cnt] = 0;
	/* buffer size check */
	if (extdev->data_buffer_size < extdev->size) {
		buffer = kzalloc(extdev->size, GFP_KERNEL);
		if (!buffer)
			return -ENOMEM;
		kfree(extdev->data_buffer);
		extdev->data_buffer = buffer;
		extdev->data_buffer_size = extdev->size;
	}
	/* data parsing */
	cur = buf;
	pdata = extdev->data_buffer;
	while ((token = strsep(&cur, ",\n")) != NULL) {
		if (!*token)
			break;
		if (val_cnt++ >= extdev->size)
			break;
		if (kstrtou8(token, 16, pdata++))
			return -EINVAL;
	}
	if (val_cnt != extdev->size)
		return -EINVAL;
	/* write transfer */
	if (!desc->io_write)
		return -EPERM;
	ret = desc->io_write(desc->rmap, extdev->reg, extdev->data_buffer, extdev->size);
	return (ret < 0) ? ret : cnt;
}

static ssize_t extdev_io_show(struct device *dev,
			      struct device_attribute *attr,
			      char *buf)
{
	struct extdev_io_device *extdev = dev_get_drvdata(dev);
	const ptrdiff_t offset = attr - extdev_io_device_attributes;
	int ret = 0;

	mutex_lock(&extdev->io_lock);
	switch (offset) {
	case EXTDEV_IO_DESC_REG:
		snprintf(buf, 256, "0x%04x\n", extdev->reg);
		break;
	case EXTDEV_IO_DESC_SIZE:
		snprintf(buf, 256, "%d\n", extdev->size);
		break;
	case EXTDEV_IO_DESC_DATA:
		ret = extdev_io_read(extdev, buf);
		break;
	case EXTDEV_IO_DESC_TYPE:
		snprintf(buf, 256, "%s\n", extdev->desc->typestr);
		break;
	case EXTDEV_IO_DESC_LOCK:
		snprintf(buf, 256, "%d\n", extdev->access_lock);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	mutex_unlock(&extdev->io_lock);
	return ret < 0 ? ret : strlen(buf);
}

static int get_parameters(char *buf, long int *param1, int num_of_par)
{
	char *token;
	int base, cnt;

	token = strsep(&buf, " ");

	for (cnt = 0; cnt < num_of_par; cnt++) {
		if (token != NULL) {
			if ((token[1] == 'x') || (token[1] == 'X'))
				base = 16;
			else
				base = 10;

			if (kstrtoul(token, base, &param1[cnt]) != 0)
				return -EINVAL;

			token = strsep(&buf, " ");
			}
		else
			return -EINVAL;
	}
	return 0;
}

static ssize_t extdev_io_store(struct device *dev,
			       struct device_attribute *attr,
			       const char *buf, size_t count)
{
	struct extdev_io_device *extdev = dev_get_drvdata(dev);
	const ptrdiff_t offset = attr - extdev_io_device_attributes;
	long int val;
	int ret = 0;

	mutex_lock(&extdev->io_lock);
	switch (offset) {
	case EXTDEV_IO_DESC_REG:
		get_parameters((char *)buf, &val, 1);
		extdev->reg = val;
		break;
	case EXTDEV_IO_DESC_SIZE:
		get_parameters((char *)buf, &val, 1);
		extdev->size = val;
		break;
	case EXTDEV_IO_DESC_DATA:
		ret = extdev_io_write(extdev, buf, count);
		break;
	case EXTDEV_IO_DESC_LOCK:
		get_parameters((char *)buf, &val, 1);
		if (!!val == extdev->access_lock)
			ret = -EFAULT;
		else
			extdev->access_lock = !!val;
		break;
	default:
		ret = -EINVAL;
	}
	mutex_unlock(&extdev->io_lock);
	return ret < 0 ? ret : count;
}

static struct attribute *extdev_io_class_attrs[] = {
	&extdev_io_device_attributes[0].attr,
	&extdev_io_device_attributes[1].attr,
	&extdev_io_device_attributes[2].attr,
	&extdev_io_device_attributes[3].attr,
	&extdev_io_device_attributes[4].attr,
	NULL,
};
ATTRIBUTE_GROUPS(extdev_io_class);

static ssize_t type_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	struct extdev_io_device *extdev = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%s\n", extdev->desc->typestr);
}
static DEVICE_ATTR_RO(type);

static struct attribute *extdev_io_identity_attrs[] = {
	&dev_attr_type.attr,
	NULL,
};
ATTRIBUTE_GROUPS(extdev_io_identity);

static const struct class extdev_io_class = {
	.name = "extdev_io",
};

struct extdev_io_resource {
	struct extdev_io_device extdev;
	bool managed;
};

static int extdev_io_device_init(struct extdev_io_device *extdev,
				 struct device *parent, struct extdev_desc *desc)
{
	const struct attribute_group **groups = extdev_io_class_groups;

	if (!parent || !desc || !desc->dirname || !desc->devname ||
	    !desc->typestr)
		return -EINVAL;

	/* Omitting both the regmap and callbacks selects identity-only sysfs. */
	if (!desc->rmap) {
		if (desc->io_read || desc->io_write)
			return -EINVAL;
		groups = extdev_io_identity_groups;
	}

	extdev->data_buffer = kzalloc(PREALLOC_RBUFFER_SIZE, GFP_KERNEL);
	if (!extdev->data_buffer)
		return -ENOMEM;

	extdev->desc = desc;
	extdev->size = 1;
	extdev->data_buffer_size = PREALLOC_RBUFFER_SIZE;
	mutex_init(&extdev->io_lock);

	extdev->dev = device_create_with_groups(&extdev_io_class, parent, 0,
						extdev, groups, "%s", desc->dirname);
	if (IS_ERR(extdev->dev)) {
		mutex_destroy(&extdev->io_lock);
		kfree(extdev->data_buffer);
		return PTR_ERR(extdev->dev);
	}

	return 0;
}

struct extdev_io_device *extdev_io_device_register(struct device *parent,
						  struct extdev_desc *desc)
{
	struct extdev_io_resource *resource;
	int ret;

	resource = kzalloc_obj(*resource);
	if (!resource)
		return ERR_PTR(-ENOMEM);

	ret = extdev_io_device_init(&resource->extdev, parent, desc);
	if (ret) {
		kfree(resource);
		return ERR_PTR(ret);
	}

	return &resource->extdev;
}
EXPORT_SYMBOL_GPL(extdev_io_device_register);

static void extdev_io_device_cleanup(struct extdev_io_device *extdev)
{
	device_unregister(extdev->dev);
	kfree(extdev->data_buffer);
	mutex_destroy(&extdev->io_lock);
}

static void devm_extdev_io_device_release(struct device *dev, void *res)
{
	struct extdev_io_resource *resource = res;

	extdev_io_device_cleanup(&resource->extdev);
}

static int devm_extdev_io_device_match(struct device *dev, void *res, void *data)
{
	return res == data;
}

void extdev_io_device_unregister(struct extdev_io_device *extdev)
{
	struct extdev_io_resource *resource;

	resource = container_of(extdev, struct extdev_io_resource, extdev);
	if (resource->managed) {
		/* Consume the matching devres so detach cannot unregister it again. */
		devres_release(extdev->dev->parent, devm_extdev_io_device_release,
			       devm_extdev_io_device_match, resource);
		return;
	}

	extdev_io_device_cleanup(extdev);
	kfree(resource);
}
EXPORT_SYMBOL_GPL(extdev_io_device_unregister);

struct extdev_io_device *devm_extdev_io_device_register(struct device *parent,
						       struct extdev_desc *desc)
{
	struct extdev_io_resource *resource;
	int ret;

	resource = devres_alloc(devm_extdev_io_device_release, sizeof(*resource),
				GFP_KERNEL);
	if (!resource)
		return ERR_PTR(-ENOMEM);

	resource->managed = true;
	ret = extdev_io_device_init(&resource->extdev, parent, desc);
	if (ret) {
		devres_free(resource);
		return ERR_PTR(ret);
	}

	devres_add(parent, resource);
	return &resource->extdev;
}
EXPORT_SYMBOL_GPL(devm_extdev_io_device_register);

static int __init extdev_io_class_init(void)
{
	return class_register(&extdev_io_class);
}

static void __exit extdev_io_class_exit(void)
{
	class_unregister(&extdev_io_class);
}

subsys_initcall(extdev_io_class_init);
module_exit(extdev_io_class_exit);

MODULE_DESCRIPTION("Extdev io class");
MODULE_AUTHOR("Gene Chen <gene_chen@richtek.com>");
MODULE_LICENSE("GPL");
