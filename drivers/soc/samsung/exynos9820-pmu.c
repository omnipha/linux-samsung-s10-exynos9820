// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2026 chiffathefox <chiffathefoxx@gmail.com>
 *
 * EXYNOS9820 PMU (Power Management Unit) support
 */

#include <linux/array_size.h>
#include <linux/bits.h>
#include <linux/debugfs.h>
#include <linux/ktime.h>
#include <linux/regmap.h>
#include <linux/seq_file.h>
#include <linux/soc/samsung/exynos-pmu.h>
#include <linux/soc/samsung/exynos-regs-pmu.h>

#include <asm/smp_plat.h>

#include "exynos-pmu.h"

struct exynos9820_cpu_pmu_regs {
	u32 inform;
	u32 mask;
	u32 int_en;
	unsigned int group;
};

/*
 * PMUCAL core00..03, core10..11, core20..21 use hardware slots 0..7.
 * Aff0 0..5 share Aff1=0; the two Mongoose M4 CPUs use Aff1=1/Aff0=0..1.
 */
static const u32 exynos9820_cpu_int_en[] = {
	0x1044, 0x10c4, 0x1144, 0x11c4,
	0x1344, 0x13c4, 0x1544, 0x15c4,
};

/*
 * Hardware limitation: two cores of the same group in C2 simultaneously
 * lock up the SoC ({0,2,4}, {1,3,5,6}, {7}). Allow only one sleeping core
 * per group; vetoing with -EBUSY makes cpuidle fall back to WFI.
 * Protected by ctx->cpupm_lock.
 */
static const u8 exynos9820_c2_group[] = { 0, 1, 0, 1, 0, 1, 1, 2 };
static int exynos9820_c2_group_owner[3] = { -1, -1, -1 };

struct s10c2_trace_cpu {
	u64 enter_seq;
	u64 exit_seq;
	u64 enter_ns;
	u64 exit_ns;
	u32 stage;
	int last_ret;
	u32 last_val;
	u32 smc_abort_cnt;
	u32 veto_cnt;
	u32 enter_ok_cnt;
};

static struct s10c2_trace_cpu s10c2_trace[8];

void s10c2_trace_mark(unsigned int cpu, u32 stage, int ret, u32 val)
{
	struct s10c2_trace_cpu *t;

	if (cpu >= ARRAY_SIZE(s10c2_trace))
		return;
	t = &s10c2_trace[cpu];
	if (stage == 1) {
		WRITE_ONCE(t->enter_seq, t->enter_seq + 1);
		WRITE_ONCE(t->enter_ns, ktime_get_mono_fast_ns());
	} else if (stage == 11) {
		WRITE_ONCE(t->exit_seq, t->exit_seq + 1);
		WRITE_ONCE(t->exit_ns, ktime_get_mono_fast_ns());
		if (!ret)
			WRITE_ONCE(t->enter_ok_cnt, t->enter_ok_cnt + 1);
	} else if (stage == 4) {
		WRITE_ONCE(t->veto_cnt, t->veto_cnt + 1);
	} else if (stage == 7 && val != 0) {
		WRITE_ONCE(t->smc_abort_cnt, t->smc_abort_cnt + 1);
	}
	WRITE_ONCE(t->last_ret, ret);
	WRITE_ONCE(t->last_val, val);
	WRITE_ONCE(t->stage, stage);
	smp_wmb();
}
EXPORT_SYMBOL_GPL(s10c2_trace_mark);

static int s10c2_trace_show(struct seq_file *m, void *v)
{
	static const u32 st_reg[8] = {
		0x1004, 0x1084, 0x1104, 0x1184,
		0x1304, 0x1384, 0x1504, 0x1584
	};
	int i;

	seq_printf(m, "now_ns=%llu grp_owner=[%d,%d,%d]\n",
		   ktime_get_mono_fast_ns(),
		   READ_ONCE(exynos9820_c2_group_owner[0]),
		   READ_ONCE(exynos9820_c2_group_owner[1]),
		   READ_ONCE(exynos9820_c2_group_owner[2]));
	if (pmu_base_addr && pmu_intr_base_addr) {
		seq_printf(m, "pmu g2_en=%#x g1_up=%#x g2_up=%#x cl0_noncpu=%#x cl2_noncpu=%#x\n",
			   readl_relaxed(pmu_intr_base_addr + EXYNOS_GRP2_INTR_BID_ENABLE),
			   readl_relaxed(pmu_intr_base_addr + EXYNOS_GRP1_INTR_BID_UPEND),
			   readl_relaxed(pmu_intr_base_addr + EXYNOS_GRP2_INTR_BID_UPEND),
			   readl_relaxed(pmu_base_addr + 0x1204),
			   readl_relaxed(pmu_base_addr + 0x1604));
	}
	for (i = 0; i < 8; i++) {
		struct s10c2_trace_cpu t;
		u32 inf = 0, st = 0, ien = 0;

		t.stage = READ_ONCE(s10c2_trace[i].stage);
		t.enter_seq = READ_ONCE(s10c2_trace[i].enter_seq);
		t.exit_seq = READ_ONCE(s10c2_trace[i].exit_seq);
		t.enter_ns = READ_ONCE(s10c2_trace[i].enter_ns);
		t.exit_ns = READ_ONCE(s10c2_trace[i].exit_ns);
		t.last_ret = READ_ONCE(s10c2_trace[i].last_ret);
		t.last_val = READ_ONCE(s10c2_trace[i].last_val);
		t.smc_abort_cnt = READ_ONCE(s10c2_trace[i].smc_abort_cnt);
		t.veto_cnt = READ_ONCE(s10c2_trace[i].veto_cnt);
		t.enter_ok_cnt = READ_ONCE(s10c2_trace[i].enter_ok_cnt);
		if (pmu_base_addr) {
			inf = readl_relaxed(pmu_base_addr + GS101_CPU_INFORM(i));
			st = readl_relaxed(pmu_base_addr + st_reg[i]);
			ien = readl_relaxed(pmu_base_addr + exynos9820_cpu_int_en[i]);
		}
		seq_printf(m, "cpu%d: stg=%u enq=%llu exq=%llu ok=%u ab=%u vt=%u ret=%d val=%#x ens=%llu xns=%llu inf=%#x st=%#x ien=%#x\n",
			   i, t.stage, t.enter_seq, t.exit_seq,
			   t.enter_ok_cnt, t.smc_abort_cnt, t.veto_cnt,
			   t.last_ret, t.last_val, t.enter_ns, t.exit_ns,
			   inf, st, ien);
	}
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(s10c2_trace);

static void exynos9820_pmu_init(void)
{
	debugfs_create_file("s10c2_trace", 0444, NULL, NULL, &s10c2_trace_fops);
}

static int exynos9820_clear_pending(struct exynos_pmu_context *ctx,
				    unsigned int status_reg,
				    unsigned int clear_reg, u32 mask)
{
	u32 pending;
	int ret;

	ret = regmap_read(ctx->pmuintrgen, status_reg, &pending);
	if (ret)
		return ret;

	return regmap_write(ctx->pmuintrgen, clear_reg, pending & mask);
}

static int exynos9820_cpu_pmu_regs(unsigned int cpu,
				   struct exynos9820_cpu_pmu_regs *regs)
{
	u64 mpidr = cpu_logical_map(cpu);
	unsigned int aff0 = MPIDR_AFFINITY_LEVEL(mpidr, 0);
	unsigned int aff1 = MPIDR_AFFINITY_LEVEL(mpidr, 1);
	unsigned int slot;

	if (cpu != smp_processor_id())
		return -EINVAL;
	if (MPIDR_AFFINITY_LEVEL(mpidr, 2) ||
	    MPIDR_AFFINITY_LEVEL(mpidr, 3))
		return -EINVAL;

	if (!aff1 && aff0 < 6)
		slot = aff0;
	else if (aff1 == 1 && aff0 < 2)
		slot = 6 + aff0;
	else
		return -EINVAL;

	regs->group = exynos9820_c2_group[slot];
	regs->inform = GS101_CPU_INFORM(slot);
	regs->mask = BIT(slot);
	regs->int_en = exynos9820_cpu_int_en[slot];
	return 0;
}

static int exynos9820_cpu_pmu_restore(struct exynos_pmu_context *ctx,
				      const struct exynos9820_cpu_pmu_regs *regs)
{
	int ret, err;

	if (exynos9820_c2_group_owner[regs->group] == (int)smp_processor_id())
		exynos9820_c2_group_owner[regs->group] = -1;

	ret = regmap_write(ctx->pmureg, regs->inform, CPU_INFORM_CLEAR);
	err = regmap_update_bits(ctx->pmuintrgen, EXYNOS_GRP2_INTR_BID_ENABLE,
				 regs->mask, 0);
	if (!ret)
		ret = err;

	err = exynos9820_clear_pending(ctx, EXYNOS_GRP2_INTR_BID_UPEND,
				       EXYNOS_GRP2_INTR_BID_CLEAR, regs->mask);
	if (!ret)
		ret = err;

	err = regmap_update_bits(ctx->pmureg, regs->int_en, BIT(3), 0);
	return ret ? ret : err;
}

static int exynos9820_cpu_pmu_offline(struct exynos_pmu_context *ctx,
				      unsigned int cpu)
	__must_hold(&ctx->cpupm_lock)
{
	struct exynos9820_cpu_pmu_regs regs;
	int ret, restore_ret;

	ret = exynos9820_cpu_pmu_regs(cpu, &regs);
	if (ret)
		return ret;

	/* Idle path only: CPU hotplug programs the PMU unconditionally. */
	if (!test_bit(cpu, ctx->in_cpuhp)) {
		if (exynos9820_c2_group_owner[regs.group] >= 0 &&
		    exynos9820_c2_group_owner[regs.group] != (int)cpu)
			return -EBUSY;
		exynos9820_c2_group_owner[regs.group] = cpu;
	}
	s10c2_trace_mark(cpu, 2, 0, regs.inform);

	ret = regmap_write(ctx->pmureg, regs.inform, CPU_INFORM_C2);
	if (ret)
		goto restore;
	ret = regmap_update_bits(ctx->pmuintrgen, EXYNOS_GRP2_INTR_BID_ENABLE,
				 regs.mask, regs.mask);
	if (ret)
		goto restore;
	ret = exynos9820_clear_pending(ctx, EXYNOS_GRP1_INTR_BID_UPEND,
				       EXYNOS_GRP1_INTR_BID_CLEAR, regs.mask);
	if (ret)
		goto restore;
	ret = exynos9820_clear_pending(ctx, EXYNOS_GRP1_INTR_BID_UPEND,
				       EXYNOS_GRP1_INTR_BID_CLEAR,
				       regs.mask << 8);
	if (ret)
		goto restore;
	ret = regmap_update_bits(ctx->pmureg, regs.int_en, BIT(3), BIT(3));
	if (!ret) {
		s10c2_trace_mark(cpu, 3, 0, regs.int_en);
		return 0;
	}

restore:
	restore_ret = exynos9820_cpu_pmu_restore(ctx, &regs);
	pr_err_ratelimited("exynos9820-pmu: CPU%u entry failed: %d (restore: %d)\n",
			   cpu, ret, restore_ret);
	return ret;
}

static int exynos9820_cpu_pmu_online(struct exynos_pmu_context *ctx,
				     unsigned int cpu)
	__must_hold(&ctx->cpupm_lock)
{
	struct exynos9820_cpu_pmu_regs regs;
	int ret;

	ret = exynos9820_cpu_pmu_regs(cpu, &regs);
	if (ret)
		return ret;

	s10c2_trace_mark(cpu, 9, 0, regs.inform);
	ret = exynos9820_cpu_pmu_restore(ctx, &regs);
	s10c2_trace_mark(cpu, 10, ret, regs.inform);
	return ret;
}

const struct exynos_pmu_data exynos9820_pmu_data = {
	.pmu_cpuhp = true,
	.pmu_init = exynos9820_pmu_init,
	.cpu_pmu_offline = exynos9820_cpu_pmu_offline,
	.cpu_pmu_online = exynos9820_cpu_pmu_online,
};
