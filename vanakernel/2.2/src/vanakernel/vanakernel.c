// SPDX-License-Identifier: GPL-2.0-only
/*
 * VanaKernel 2.2 — openVana's kernel identity and tuning profiles.
 *
 *   /proc/vanakernel              human-readable summary
 *   /sys/kernel/vanakernel/       name, version, edition, linux, features,
 *                                 profile (read/write), default_profile, profiles
 *   vanakernel.profile=NAME       boot parameter: start with another profile
 *
 * A profile sets vm.swappiness, vm.max_map_count and (x86) kernel.split_lock_mitigate.
 * The built-in default profile is chosen in the kernel configuration; its values are
 * the Linux defaults from the start (see the VanaKernel patches).
 */
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/utsname.h>
#include <generated/utsrelease.h>

#define VK_NAME "VanaKernel"

/* the Linux settings a profile changes (mm/vmscan.c, mm/util.c, arch/x86/kernel/cpu/bus_lock.c) */
extern int vm_swappiness;
extern int sysctl_max_map_count;
#ifdef CONFIG_X86_BUS_LOCK_DETECT
extern unsigned int sysctl_sld_mitigate;
#endif

struct vk_profile {
	const char *name;
	int swappiness;			/* vm.swappiness */
	int max_map_count;		/* vm.max_map_count */
	unsigned int split_lock_mitigate;	/* kernel.split_lock_mitigate */
};

/* keep in step with the VANAKERNEL_* defaults in Kconfig */
static const struct vk_profile vk_profiles[] = {
	{ "desktop", 30, 1048576,               1 },
	{ "gaming",  30, 1048576,               0 },
	{ "server",  60, DEFAULT_MAX_MAP_COUNT, 1 },
};

static const struct vk_profile *vk_current = &vk_profiles[0];
static const struct vk_profile *vk_boot __initdata;
static DEFINE_MUTEX(vk_lock);

static const char *const vk_features[] = {
	"vanakernel-identity",
	"profile-switching",
#ifdef CONFIG_VANAKERNEL_LOGO
	"boot-logo",
#endif
#ifdef CONFIG_NTSYNC
	"ntsync",
#endif
#if defined(CONFIG_ANDROID_BINDER_IPC) || defined(CONFIG_ANDROID_BINDER_IPC_RUST)
	"android-binder",
#endif
#ifdef CONFIG_MODULE_COMPRESS_ZSTD
	"zstd-modules",
#endif
	NULL
};

static const struct vk_profile *vk_find(const char *name)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(vk_profiles); i++)
		if (sysfs_streq(name, vk_profiles[i].name))
			return &vk_profiles[i];
	return NULL;
}

static void vk_apply(const struct vk_profile *p)
{
	WRITE_ONCE(vm_swappiness, p->swappiness);
	WRITE_ONCE(sysctl_max_map_count, p->max_map_count);
#ifdef CONFIG_X86_BUS_LOCK_DETECT
	WRITE_ONCE(sysctl_sld_mitigate, p->split_lock_mitigate);
#endif
	WRITE_ONCE(vk_current, p);
}

static int __init vk_profile_setup(char *arg)
{
	vk_boot = vk_find(arg);
	if (!vk_boot)
		pr_warn("%s: unknown profile \"%s\" (use desktop, gaming or server)\n", VK_NAME, arg);
	return 1;
}
__setup("vanakernel.profile=", vk_profile_setup);

/* "7.4.2-VanaKernel2.2" -> "7.4.2", and "7.4.0-…" -> "7.4" (kernel.org's name for it) */
static int vk_linux_version(char *buf, size_t n)
{
	size_t i, dots = 0;

	for (i = 0; i + 1 < n && UTS_RELEASE[i] && UTS_RELEASE[i] != '-'; i++)
		dots += (buf[i] = UTS_RELEASE[i]) == '.';
	buf[i] = '\0';
	if (dots == 2 && i >= 2 && buf[i - 1] == '0' && buf[i - 2] == '.')
		buf[i -= 2] = '\0';
	return i;
}

static int vk_features_line(char *buf, size_t n)
{
	int len = 0, i;

	for (i = 0; vk_features[i]; i++)
		len += scnprintf(buf + len, n - len, "%s%s", i ? " " : "", vk_features[i]);
	return len;
}

static int vk_profiles_line(char *buf, size_t n)
{
	int len = 0, i;

	for (i = 0; i < ARRAY_SIZE(vk_profiles); i++)
		len += scnprintf(buf + len, n - len, "%s%s", i ? " " : "", vk_profiles[i].name);
	return len;
}

static int vk_proc_show(struct seq_file *m, void *v)
{
	char lv[32], feat[256], prof[64];

	vk_linux_version(lv, sizeof(lv));
	vk_features_line(feat, sizeof(feat));
	vk_profiles_line(prof, sizeof(prof));
	seq_printf(m, "%s %s\n", VK_NAME, CONFIG_VANAKERNEL_VERSION);
	seq_printf(m, "Edition:   %s\n", CONFIG_VANAKERNEL_EDITION);
	seq_printf(m, "Profile:   %s (default: %s)\n", READ_ONCE(vk_current)->name,
		   CONFIG_VANAKERNEL_PROFILE);
	seq_printf(m, "Profiles:  %s (switch: echo NAME > /sys/kernel/vanakernel/profile)\n", prof);
	seq_printf(m, "Based on:  Linux %s\n", lv);
	seq_printf(m, "Release:   %s\n", init_utsname()->release);
	seq_printf(m, "Features:  %s\n", feat);
	seq_printf(m, "Settings:  vm.swappiness=%d vm.max_map_count=%d",
		   READ_ONCE(vm_swappiness), READ_ONCE(sysctl_max_map_count));
#ifdef CONFIG_X86_BUS_LOCK_DETECT
	seq_printf(m, " kernel.split_lock_mitigate=%u", READ_ONCE(sysctl_sld_mitigate));
#endif
	seq_putc(m, '\n');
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
VK_ATTR(default_profile, "%s", CONFIG_VANAKERNEL_PROFILE);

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

static ssize_t profiles_show(struct kobject *k, struct kobj_attribute *a, char *buf)
{
	int len = vk_profiles_line(buf, PAGE_SIZE - 1);

	buf[len++] = '\n';
	return len;
}
static struct kobj_attribute profiles_attr = __ATTR_RO(profiles);

static ssize_t profile_show(struct kobject *k, struct kobj_attribute *a, char *buf)
{
	return sysfs_emit(buf, "%s\n", READ_ONCE(vk_current)->name);
}

static ssize_t profile_store(struct kobject *k, struct kobj_attribute *a,
			     const char *buf, size_t count)
{
	const struct vk_profile *p = vk_find(buf);

	if (!p)
		return -EINVAL;
	mutex_lock(&vk_lock);
	vk_apply(p);
	mutex_unlock(&vk_lock);
	pr_info("%s: switched to the %s profile\n", VK_NAME, p->name);
	return count;
}
static struct kobj_attribute profile_attr = __ATTR_RW(profile);

static struct attribute *vk_attrs[] = {
	&name_attr.attr, &version_attr.attr, &edition_attr.attr, &linux_attr.attr,
	&features_attr.attr, &profile_attr.attr, &default_profile_attr.attr,
	&profiles_attr.attr, NULL
};
static const struct attribute_group vk_group = { .attrs = vk_attrs };

static int __init vanakernel_init(void)
{
	const struct vk_profile *def = vk_find(CONFIG_VANAKERNEL_PROFILE);
	struct kobject *kobj;
	char lv[32];

	/* the default profile's values are already in place (Linux defaults, see the patches) */
	if (def)
		vk_current = def;
	if (vk_boot && vk_boot != vk_current)
		vk_apply(vk_boot);

	vk_linux_version(lv, sizeof(lv));
	pr_info("%s %s (%s edition, %s profile), based on Linux %s\n", VK_NAME,
		CONFIG_VANAKERNEL_VERSION, CONFIG_VANAKERNEL_EDITION, vk_current->name, lv);

	proc_create_single("vanakernel", 0444, NULL, vk_proc_show);
	kobj = kobject_create_and_add("vanakernel", kernel_kobj);
	if (!kobj || sysfs_create_group(kobj, &vk_group))
		pr_warn("%s: could not create /sys/kernel/vanakernel\n", VK_NAME);
	return 0;
}
fs_initcall(vanakernel_init);
