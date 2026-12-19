// SPDX-License-Identifier: GPL-2.0-only
/*
 * VanaKernel — openVana's kernel identity.
 *
 *   /proc/vanakernel              human-readable summary
 *   /sys/kernel/vanakernel/       name, version, edition, profile, linux, features
 *
 * The tuning itself (swappiness, max_map_count, split-lock handling, logo)
 * is done where Linux keeps those defaults; see the VanaKernel patches.
 */
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/swap.h>
#include <linux/mm.h>
#include <linux/sysfs.h>
#include <linux/utsname.h>
#include <generated/utsrelease.h>

#define VK_NAME "VanaKernel"

static const char *const vk_features[] = {
	"vanakernel-identity",
	"profile-" CONFIG_VANAKERNEL_PROFILE,
#ifdef CONFIG_VANAKERNEL_LOGO
	"boot-logo",
#endif
#ifndef CONFIG_VANAKERNEL_SPLIT_LOCK_MITIGATE
	"no-split-lock-slowdown",
#endif
#ifdef CONFIG_NTSYNC
	"ntsync",
#endif
#ifdef CONFIG_ANDROID_BINDER_IPC
	"android-binder",
#endif
#ifdef CONFIG_MODULE_COMPRESS_ZSTD
	"zstd-modules",
#endif
	NULL
};

/* "7.3.10-VanaKernel2.1" -> "7.3.10" */
static int vk_linux_version(char *buf, size_t n)
{
	size_t i;

	for (i = 0; i + 1 < n && UTS_RELEASE[i] && UTS_RELEASE[i] != '-'; i++)
		buf[i] = UTS_RELEASE[i];
	buf[i] = '\0';
	return i;
}

static int vk_features_line(char *buf, size_t n)
{
	int len = 0, i;

	for (i = 0; vk_features[i]; i++)
		len += scnprintf(buf + len, n - len, "%s%s", i ? " " : "", vk_features[i]);
	return len;
}

static int vk_proc_show(struct seq_file *m, void *v)
{
	char lv[32], feat[256];

	vk_linux_version(lv, sizeof(lv));
	vk_features_line(feat, sizeof(feat));
	seq_printf(m, "%s %s\n", VK_NAME, CONFIG_VANAKERNEL_VERSION);
	seq_printf(m, "Edition:   %s\n", CONFIG_VANAKERNEL_EDITION);
	seq_printf(m, "Profile:   %s\n", CONFIG_VANAKERNEL_PROFILE);
	seq_printf(m, "Based on:  Linux %s\n", lv);
	seq_printf(m, "Release:   %s\n", init_utsname()->release);
	seq_printf(m, "Features:  %s\n", feat);
	seq_printf(m, "Defaults:  vm.swappiness=%d vm.max_map_count=%d\n",
		   CONFIG_VANAKERNEL_SWAPPINESS, CONFIG_VANAKERNEL_MAX_MAP_COUNT);
	return 0;
}

#define VK_ATTR(_name, _fmt, ...)						\
static ssize_t _name##_show(struct kobject *k, struct kobj_attribute *a, char *buf) \
{										\
	return sysfs_emit(buf, _fmt "\n", ##__VA_ARGS__);			\
}										\
static struct kobj_attribute _name##_attr = __ATTR_RO(_name)

VK_ATTR(name, "%s", VK_NAME);
VK_ATTR(version, "%s", CONFIG_VANAKERNEL_VERSION);
VK_ATTR(edition, "%s", CONFIG_VANAKERNEL_EDITION);
VK_ATTR(profile, "%s", CONFIG_VANAKERNEL_PROFILE);

static ssize_t vk_linux_show(struct kobject *k, struct kobj_attribute *a, char *buf)
{
	char lv[32];

	vk_linux_version(lv, sizeof(lv));
	return sysfs_emit(buf, "%s\n", lv);
}
/* spelled out: "linux" is a predefined macro (= 1) in GNU C, so __ATTR_RO(linux) cannot work */
static struct kobj_attribute linux_attr = {
	.attr = { .name = "linux", .mode = 0444 },
	.show = vk_linux_show,
};

static ssize_t features_show(struct kobject *k, struct kobj_attribute *a, char *buf)
{
	int len = vk_features_line(buf, PAGE_SIZE - 1);

	buf[len++] = '\n';
	return len;
}
static struct kobj_attribute features_attr = __ATTR_RO(features);

static struct attribute *vk_attrs[] = {
	&name_attr.attr, &version_attr.attr, &edition_attr.attr,
	&profile_attr.attr, &linux_attr.attr, &features_attr.attr, NULL
};
static const struct attribute_group vk_group = { .attrs = vk_attrs };

static int __init vanakernel_init(void)
{
	struct kobject *kobj;
	char lv[32];

	vk_linux_version(lv, sizeof(lv));
	pr_info("%s %s (%s, %s profile), based on Linux %s\n", VK_NAME,
		CONFIG_VANAKERNEL_VERSION, CONFIG_VANAKERNEL_EDITION,
		CONFIG_VANAKERNEL_PROFILE, lv);

	proc_create_single("vanakernel", 0444, NULL, vk_proc_show);
	kobj = kobject_create_and_add("vanakernel", kernel_kobj);
	if (!kobj || sysfs_create_group(kobj, &vk_group))
		pr_warn("%s: could not create /sys/kernel/vanakernel\n", VK_NAME);
	return 0;
}
fs_initcall(vanakernel_init);
