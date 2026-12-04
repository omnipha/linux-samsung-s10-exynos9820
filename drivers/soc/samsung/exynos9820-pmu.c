// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2026 chiffathefox <chiffathefoxx@gmail.com>
 *
 * EXYNOS9820 PMU (Power Management Unit) support
 */

#include <linux/array_size.h>
#include <linux/bits.h>
#include <linux/regmap.h>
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

	if (cpu == 4 || cpu == 5) {
		static int pmu_off_cnt[8];

		if (pmu_off_cnt[cpu] < (cpu == 4 ? 4 : 1)) {
			u32 inf = 0, ien = 0, st = 0, g2e = 0, g1u = 0, g2u = 0;
			static const u32 st_reg[] = { 0x1004, 0x1084, 0x1104, 0x1184, 0x1304, 0x1384, 0x1504, 0x1584 };

			pmu_off_cnt[cpu]++;
			regmap_read(ctx->pmureg, regs.inform, &inf);
			regmap_read(ctx->pmureg, regs.int_en, &ien);
			regmap_read(ctx->pmureg, st_reg[cpu], &st);
			regmap_read(ctx->pmuintrgen, EXYNOS_GRP2_INTR_BID_ENABLE, &g2e);
			regmap_read(ctx->pmuintrgen, EXYNOS_GRP1_INTR_BID_UPEND, &g1u);
			regmap_read(ctx->pmuintrgen, EXYNOS_GRP2_INTR_BID_UPEND, &g2u);
			printk_deferred(KERN_INFO "s10c2-pmu: off-pre cpu=%u #%d inf=%#x st=%#x ien=%#x g2e=%#x g1u=%#x g2u=%#x\n",
					cpu, pmu_off_cnt[cpu], inf, st, ien, g2e, g1u, g2u);
		}
	}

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
		if (cpu == 4 || cpu == 5) {
			static int pmu_post_cnt[8];

			if (pmu_post_cnt[cpu] < (cpu == 4 ? 4 : 1)) {
				u32 g1u = 0, g2e = 0, ien = 0;

				pmu_post_cnt[cpu]++;
				regmap_read(ctx->pmureg, regs.int_en, &ien);
				regmap_read(ctx->pmuintrgen, EXYNOS_GRP2_INTR_BID_ENABLE, &g2e);
				regmap_read(ctx->pmuintrgen, EXYNOS_GRP1_INTR_BID_UPEND, &g1u);
				printk_deferred(KERN_INFO "s10c2-pmu: off-post cpu=%u #%d ien=%#x g2e=%#x g1u=%#x\n",
						cpu, pmu_post_cnt[cpu], ien, g2e, g1u);
			}
		}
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

	return exynos9820_cpu_pmu_restore(ctx, &regs);
}

const struct exynos_pmu_data exynos9820_pmu_data = {
	.pmu_cpuhp = true,
	.cpu_pmu_offline = exynos9820_cpu_pmu_offline,
	.cpu_pmu_online = exynos9820_cpu_pmu_online,
};
