#include <linux/module.h>
#define INCLUDE_VERMAGIC
#include <linux/build-salt.h>
#include <linux/elfnote-lto.h>
#include <linux/export-internal.h>
#include <linux/vermagic.h>
#include <linux/compiler.h>

BUILD_SALT;
BUILD_LTO_INFO;

MODULE_INFO(vermagic, VERMAGIC_STRING);
MODULE_INFO(name, KBUILD_MODNAME);

extern int init_module(void);
extern void cleanup_module(void);

__visible struct module __this_module
__section(".gnu.linkonce.this_module") = {
	.name = KBUILD_MODNAME,
	.init = init_module,
#ifdef CONFIG_MODULE_UNLOAD
	.exit = cleanup_module,
#endif
	.arch = MODULE_ARCH_INIT,
};

MODULE_INFO(depends, "");

static const struct modversion_info ____versions[]
__used __section("__versions") = {
	{ 0xea759d7f, "module_layout" },
	{ 0x92997ed8, "_printk" },
	{ 0x79345cb9, "register_kretprobe" },
	{ 0xce598ef2, "unregister_kretprobe" },
	{ 0xa9d5e9c6, "dev_get_by_name" },
	{ 0xe139b2bb, "init_net" },
	{ 0xbb183429, "param_ops_charp" },
	{ 0xf70e4a4d, "preempt_schedule_notrace" },
};
