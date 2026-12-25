// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <asm/ptrace.h>

static int *vif_num_ptr;

/* Read relocated ADRP+LDR at the stock offset to find monitor_vif_num. */
static int resolve_vif_num(unsigned long func)
{
	unsigned long pc = func + 0xf8;
	u32 insn0 = READ_ONCE(*(u32 *)pc);
	u32 insn1 = READ_ONCE(*(u32 *)(pc + 4));
	s64 immhi = (insn0 >> 5) & 0x7ffff;
	s64 immlo = (insn0 >> 29) & 3;
	s64 imm = (immhi << 2) | immlo;
	unsigned long page;
	unsigned long addr;

	if ((insn0 & 0x9f000000) != 0x90000000 ||
	    (insn1 & 0xffc00000) != 0xb9400000 ||
	    (insn0 & 31) != 8 || ((insn1 >> 5) & 31) != 8 || (insn1 & 31) != 8) {
		pr_err("mon_helper: unexpected monitor_vif_num access 0x%08x 0x%08x at %px\n",
		       insn0, insn1, (void *)pc);
		return -EINVAL;
	}

	if (imm & (1LL << 20))
		imm |= ~((1LL << 21) - 1);

	page = pc & ~0xfffUL;
	addr = page + ((unsigned long)imm << 12) + ((((insn1 >> 10) & 0xfff)) << 2);
	vif_num_ptr = (int *)addr;
	return 0;
}

static int start_pre_handler(struct kprobe *p, struct pt_regs *regs)
{
	if (READ_ONCE(vif_num_ptr))
		WRITE_ONCE(*vif_num_ptr, 1);
	return 0;
}

static struct kprobe start_kp = {
	.symbol_name = "slsi_start_monitor_mode",
	.pre_handler = start_pre_handler,
};

static int __init mon_helper_init(void)
{
	int ret = register_kprobe(&start_kp);

	if (ret) {
		pr_err("mon_helper: register_kprobe failed: %d\n", ret);
		return ret;
	}
	ret = resolve_vif_num((unsigned long)start_kp.addr);
	if (ret) {
		unregister_kprobe(&start_kp);
		return ret;
	}
	pr_info("mon_helper: monitor_vif_num before=%d\n", READ_ONCE(*vif_num_ptr));
	WRITE_ONCE(*vif_num_ptr, 1);
	pr_info("mon_helper: monitor_vif_num at %px set to %d\n", vif_num_ptr,
		READ_ONCE(*vif_num_ptr));
	return 0;
}

static void __exit mon_helper_exit(void)
{
	unregister_kprobe(&start_kp);
	if (vif_num_ptr) {
		WRITE_ONCE(*vif_num_ptr, 2);
		pr_info("mon_helper: restored monitor_vif_num to %d\n",
			READ_ONCE(*vif_num_ptr));
	}
	pr_info("mon_helper: disarmed\n");
}

module_init(mon_helper_init);
module_exit(mon_helper_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Set monitor_vif_num=1 during monitor start and restore 2 on unload");
