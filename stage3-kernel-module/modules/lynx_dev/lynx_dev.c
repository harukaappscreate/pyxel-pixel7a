// SPDX-License-Identifier: GPL-2.0
/*
 * Safe read-only Device Tree & scratch-note misc device (/dev/lynx_demo)
 * for Stage 3 learning on Pixel 7a (lynx).
 * Does NOT touch voltage, clock, thermal, or charging registers.
 */
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/uaccess.h>

#define NOTE_MAX 128

static DEFINE_MUTEX(lynx_demo_lock);
static char lynx_demo_note[NOTE_MAX] = "(none)";
static char lynx_dt_model[96] = "unknown";
static char lynx_dt_compat[96] = "unknown";
static int lynx_bootargs_len = -1;

static void read_dt_info(void)
{
	struct device_node *root = of_find_node_by_path("/");
	struct device_node *chosen;
	const char *str = NULL;
	int len = 0;

	if (root) {
		if (of_property_read_string(root, "model", &str) == 0 && str)
			strscpy(lynx_dt_model, str, sizeof(lynx_dt_model));
		str = of_get_property(root, "compatible", &len);
		if (str && len > 0)
			strscpy(lynx_dt_compat, str, sizeof(lynx_dt_compat));
		of_node_put(root);
	}

	chosen = of_find_node_by_path("/chosen");
	if (chosen) {
		if (of_get_property(chosen, "bootargs", &len))
			lynx_bootargs_len = len;
		of_node_put(chosen);
	}
}

static ssize_t lynx_demo_read(struct file *filp, char __user *buf,
			      size_t count, loff_t *ppos)
{
	char out[384];
	int n;

	mutex_lock(&lynx_demo_lock);
	n = scnprintf(out, sizeof(out),
		      "device=lynx_demo\n"
		      "dt_model=%s\n"
		      "dt_compatible=%s\n"
		      "chosen_bootargs_len=%d\n"
		      "jiffies=%lu\n"
		      "note=%s\n",
		      lynx_dt_model, lynx_dt_compat, lynx_bootargs_len,
		      jiffies, lynx_demo_note);
	mutex_unlock(&lynx_demo_lock);

	return simple_read_from_buffer(buf, count, ppos, out, n);
}

static ssize_t lynx_demo_write(struct file *filp, const char __user *buf,
			       size_t count, loff_t *ppos)
{
	size_t n = min_t(size_t, count, NOTE_MAX - 1);

	mutex_lock(&lynx_demo_lock);
	if (copy_from_user(lynx_demo_note, buf, n)) {
		mutex_unlock(&lynx_demo_lock);
		return -EFAULT;
	}
	lynx_demo_note[n] = '\0';
	if (n > 0 && lynx_demo_note[n - 1] == '\n')
		lynx_demo_note[n - 1] = '\0';
	pr_info("lynx_dev: note updated='%s'\n", lynx_demo_note);
	mutex_unlock(&lynx_demo_lock);

	return count;
}

static const struct file_operations lynx_demo_fops = {
	.owner = THIS_MODULE,
	.read = lynx_demo_read,
	.write = lynx_demo_write,
	.llseek = default_llseek,
};

static struct miscdevice lynx_demo_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "lynx_demo",
	.fops = &lynx_demo_fops,
	.mode = 0600,
};

static int __init lynx_dev_init(void)
{
	int ret;

	read_dt_info();
	ret = misc_register(&lynx_demo_dev);
	if (ret) {
		pr_err("lynx_dev: misc_register failed: %d\n", ret);
		return ret;
	}
	pr_info("lynx_dev: registered /dev/lynx_demo (model=%s, compat=%s, bootargs_len=%d)\n",
		lynx_dt_model, lynx_dt_compat, lynx_bootargs_len);
	return 0;
}

static void __exit lynx_dev_exit(void)
{
	misc_deregister(&lynx_demo_dev);
	pr_info("lynx_dev: unregistered /dev/lynx_demo\n");
}

module_init(lynx_dev_init);
module_exit(lynx_dev_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("haruka_apps");
MODULE_DESCRIPTION("Safe Device Tree reader misc device for Pixel 7a (lynx)");
MODULE_VERSION("1.0");
