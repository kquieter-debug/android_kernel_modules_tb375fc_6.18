/* SPDX-License-Identifier: GPL-2.0 */
#ifndef PANEL_NT36532_LK_H
#define PANEL_NT36532_LK_H

#include <linux/device.h>
#include <linux/errno.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/stddef.h>
#include <linux/string.h>

struct nt36532_lk_videolfb {
	u64 fb_base;
	u32 islcmfound;
	u32 fps;
	u32 vram;
	char lcmname[];
};

static inline int nt36532_lk_videolfb_state(const char *expected_lcmname)
{
	struct device_node *chosen;
	const char *lcmname;
	const void *property;
	u32 islcmfound;
	int len;
	size_t name_offset = offsetof(struct nt36532_lk_videolfb, lcmname);
	size_t name_len;

	if (!expected_lcmname)
		return -EINVAL;

	chosen = of_find_node_by_path("/chosen");
	if (!chosen)
		return 0;

	property = of_get_property(chosen, "atag,videolfb", &len);
	of_node_put(chosen);
	if (!property)
		return 0;

	if (len < 0 || (size_t)len < name_offset + 1)
		return -EINVAL;

	memcpy(&islcmfound, (const char *)property +
	       offsetof(struct nt36532_lk_videolfb, islcmfound),
	       sizeof(islcmfound));
	if (!(islcmfound & 0xffff))
		return 0;

	lcmname = (const char *)property + name_offset;
	name_len = len - name_offset;
	if (!memchr(lcmname, '\0', name_len))
		return -EINVAL;

	return strcmp(lcmname, expected_lcmname) ? -ENODEV : 1;
}

static inline int nt36532_lk_handoff(struct device *dev,
				     const char *expected_lcmname)
{
	struct device_node *endpoint, *remote;
	int selected;

	if (!dev || !dev->parent || !dev->parent->of_node || !dev->of_node ||
	    !expected_lcmname)
		return -EINVAL;

	endpoint = of_graph_get_next_endpoint(dev->parent->of_node, NULL);
	if (!endpoint)
		return -EPROBE_DEFER;

	remote = of_graph_get_remote_port_parent(endpoint);
	of_node_put(endpoint);
	if (!remote)
		return -EPROBE_DEFER;
	selected = remote == dev->of_node;
	of_node_put(remote);
	if (!selected)
		return -ENODEV;

	return nt36532_lk_videolfb_state(expected_lcmname);
}

#endif
