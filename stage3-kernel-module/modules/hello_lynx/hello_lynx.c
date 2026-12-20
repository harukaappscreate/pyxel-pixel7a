// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>

static char *msg = "hello from Pixel 7a (lynx)!";
module_param(msg, charp, 0444);
MODULE_PARM_DESC(msg, "Message printed to dmesg on load");

static int __init hello_lynx_init(void)
{
	pr_info("hello_lynx: loaded on Pixel 7a (lynx)! msg=%s\n", msg);
	return 0;
}

static void __exit hello_lynx_exit(void)
{
	pr_info("hello_lynx: unloaded cleanly\n");
}

module_init(hello_lynx_init);
module_exit(hello_lynx_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("haruka_apps");
MODULE_DESCRIPTION("Minimal dmesg test kernel module for Pixel 7a (lynx)");
MODULE_VERSION("1.0");
