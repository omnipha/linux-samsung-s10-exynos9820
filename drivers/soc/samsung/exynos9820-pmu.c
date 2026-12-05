// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2026 chiffathefox <chiffathefoxx@gmail.com>
 *
 * EXYNOS9820 PMU (Power Management Unit) support
 */

#include <linux/array_size.h>
#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/cpufreq.h>
#include <linux/cpumask.h>
#include <linux/mutex.h>
#include <linux/pm_qos.h>
#include <linux/regmap.h>
#include <linux/smp.h>
#include <linux/soc/samsung/exynos-pmu.h>
#include <linux/soc/samsung/exynos-regs-pmu.h>

#include <asm/smp_plat.h>

#include "exynos-pmu.h"

struct exynos9820_cpu_pmu_regs {
	u32 inform;
	u32 mask;
	u32 int_en;
	unsigned int slot;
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

#ifdef CONFIG_CPU_FREQ
struct exynos9820_ank_perf_entry {
	u32 cl1_freq_khz;
	u32 cl0_min_khz;
};

/*
 * Exynos 9820 vendor ank-perf constraint (Cluster 1 -> Cluster 0):
 * CPU4-5 share cluster/power infrastructure with CPU0-3. When CPU4-5 runs
 * at >= 1066 MHz while CPU0-3 is below the paired minimum frequency, CPU4/5
 * C2 entry hangs in EL3/ACPM.
 */
static const struct exynos9820_ank_perf_entry exynos9820_ank_perf_table[] = {
	{ 2314000, 1300000 },
	{ 2106000, 1157000 },
	{ 1898000, 1053000 },
	{ 1690000,  949000 },
	{ 1404000,  806000 },
	{ 1066000,  650000 },
};

static DEFINE_MUTEX(exynos9820_ank_lock);
static struct freq_qos_request exynos9820_cl0_min_req;
static bool exynos9820_cl0_qos_active;
static u32 exynos9820_cl0_qos_val;
static u32 exynos9820_cl0_safe_freq;
static u32 exynos9820_cl1_req_freq = U32_MAX;
static bool exynos9820_cl0_ready;
static bool exynos9820_cl1_ready;

static u32 exynos9820_cl1_min_cl0_freq(u32 cl1_freq_khz)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(exynos9820_ank_perf_table); i++) {
		if (cl1_freq_khz >= exynos9820_ank_perf_table[i].cl1_freq_khz)
			return exynos9820_ank_perf_table[i].cl0_min_khz;
	}

	return 0;
}

static bool exynos9820_cl1_c2_allowed(void)
{
	u32 cl0_freq, cl1_freq;

	if (!READ_ONCE(exynos9820_cl0_ready) ||
	    !READ_ONCE(exynos9820_cl1_ready))
		return false;

	smp_rmb();
	cl1_freq = READ_ONCE(exynos9820_cl1_req_freq);
	cl0_freq = READ_ONCE(exynos9820_cl0_safe_freq);
	return cl0_freq >= exynos9820_cl1_min_cl0_freq(cl1_freq);
}

static bool exynos9820_cl1_in_c2(void)
{
	return READ_ONCE(exynos9820_c2_group_owner[0]) == 4 ||
	       READ_ONCE(exynos9820_c2_group_owner[1]) == 5;
}

static u32 exynos9820_policy_initial_freq(struct cpufreq_policy *policy)
{
	if (policy->cur)
		return policy->cur;
	if (policy->clk)
		return clk_get_rate(policy->clk) / 1000;
	return 0;
}

static void exynos9820_sync_cl0_hw(struct cpufreq_policy *pol0)
{
	down_write_nested(&pol0->rwsem, SINGLE_DEPTH_NESTING);
	refresh_frequency_limits(pol0);
	up_write(&pol0->rwsem);
}

static void exynos9820_apply_cl0_min(u32 min_khz, bool sync_hw)
{
	struct cpufreq_policy *pol0;
	int ret;

	mutex_lock(&exynos9820_ank_lock);
	if (!exynos9820_cl0_qos_active) {
		mutex_unlock(&exynos9820_ank_lock);
		return;
	}
	if (min_khz != exynos9820_cl0_qos_val) {
		ret = freq_qos_update_request(&exynos9820_cl0_min_req, min_khz);
		if (ret >= 0)
			exynos9820_cl0_qos_val = min_khz;
	}
	mutex_unlock(&exynos9820_ank_lock);

	if (!sync_hw || !min_khz || READ_ONCE(exynos9820_cl0_safe_freq) >= min_khz)
		return;

	pol0 = cpufreq_cpu_get(0);
	if (!pol0)
		return;

	if (READ_ONCE(exynos9820_cl0_safe_freq) < min_khz)
		exynos9820_sync_cl0_hw(pol0);
	cpufreq_cpu_put(pol0);
}

static void exynos9820_attach_cl0_policy(struct cpufreq_policy *pol0,
					 bool sync_hw)
{
	u32 init_cl0, req_cl0;
	int ret;

	init_cl0 = exynos9820_policy_initial_freq(pol0);
	if (init_cl0) {
		WRITE_ONCE(exynos9820_cl0_safe_freq, init_cl0);
		smp_wmb();
		WRITE_ONCE(exynos9820_cl0_ready, true);
	}

	req_cl0 = READ_ONCE(exynos9820_cl1_ready) ?
		  exynos9820_cl1_min_cl0_freq(READ_ONCE(exynos9820_cl1_req_freq)) :
		  0;

	mutex_lock(&exynos9820_ank_lock);
	if (!exynos9820_cl0_qos_active) {
		ret = freq_qos_add_request(&pol0->constraints,
					   &exynos9820_cl0_min_req,
					   FREQ_QOS_MIN, req_cl0);
		if (ret >= 0) {
			exynos9820_cl0_qos_active = true;
			exynos9820_cl0_qos_val = req_cl0;
		} else {
			pr_warn("exynos9820-pmu: failed to add cl0 min qos: %d\n",
				ret);
		}
	}
	mutex_unlock(&exynos9820_ank_lock);

	if (sync_hw && req_cl0 > 0 && READ_ONCE(exynos9820_cl0_safe_freq) < req_cl0)
		exynos9820_sync_cl0_hw(pol0);
}

static void exynos9820_attach_cl1_policy(struct cpufreq_policy *pol4,
					 bool sync_hw)
{
	u32 init_cl1 = exynos9820_policy_initial_freq(pol4);

	if (!init_cl1)
		return;

	WRITE_ONCE(exynos9820_cl1_req_freq, init_cl1);
	smp_wmb();
	WRITE_ONCE(exynos9820_cl1_ready, true);
	exynos9820_apply_cl0_min(exynos9820_cl1_min_cl0_freq(init_cl1), sync_hw);
}

static int exynos9820_cpufreq_policy_cb(struct notifier_block *nb,
					unsigned long val, void *data)
{
	struct cpufreq_policy *policy = data;

	switch (val) {
	case CPUFREQ_CREATE_POLICY:
		if (cpumask_test_cpu(0, policy->cpus))
			exynos9820_attach_cl0_policy(policy, false);
		else if (cpumask_test_cpu(4, policy->cpus))
			exynos9820_attach_cl1_policy(policy, true);
		break;
	case CPUFREQ_REMOVE_POLICY:
		if (cpumask_test_cpu(0, policy->cpus)) {
			WRITE_ONCE(exynos9820_cl0_ready, false);
			smp_mb();
			if (exynos9820_cl1_in_c2())
				kick_all_cpus_sync();
			WRITE_ONCE(exynos9820_cl0_safe_freq, 0);
			mutex_lock(&exynos9820_ank_lock);
			if (exynos9820_cl0_qos_active) {
				freq_qos_remove_request(&exynos9820_cl0_min_req);
				exynos9820_cl0_qos_active = false;
				exynos9820_cl0_qos_val = 0;
			}
			mutex_unlock(&exynos9820_ank_lock);
		} else if (cpumask_test_cpu(4, policy->cpus)) {
			WRITE_ONCE(exynos9820_cl1_ready, false);
			smp_mb();
			if (exynos9820_cl1_in_c2())
				kick_all_cpus_sync();
			WRITE_ONCE(exynos9820_cl1_req_freq, U32_MAX);
			exynos9820_apply_cl0_min(0, false);
		}
		break;
	}

	return NOTIFY_OK;
}

static int exynos9820_cpufreq_trans_cb(struct notifier_block *nb,
				       unsigned long val, void *data)
{
	struct cpufreq_freqs *freqs = data;
	struct cpufreq_policy *policy = freqs->policy;

	if (cpumask_test_cpu(0, policy->cpus)) {
		if (val == CPUFREQ_PRECHANGE) {
			u32 safe = min(freqs->old, freqs->new);
			u32 req_cl0;

			WRITE_ONCE(exynos9820_cl0_safe_freq, safe);
			/* Pair with smp_mb() in cpu_pmu_offline() (Dekker). */
			smp_mb();
			WRITE_ONCE(exynos9820_cl0_ready, true);

			req_cl0 = READ_ONCE(exynos9820_cl1_ready) ?
				  exynos9820_cl1_min_cl0_freq(READ_ONCE(exynos9820_cl1_req_freq)) :
				  0;
			if (safe < req_cl0 && exynos9820_cl1_in_c2())
				kick_all_cpus_sync();
		} else if (val == CPUFREQ_POSTCHANGE) {
			WRITE_ONCE(exynos9820_cl0_safe_freq, freqs->new);
			smp_wmb();
			WRITE_ONCE(exynos9820_cl0_ready, true);
		}
	} else if (cpumask_test_cpu(4, policy->cpus)) {
		if (val == CPUFREQ_PRECHANGE) {
			u32 worst = max(freqs->old, freqs->new);
			u32 req_cl0 = exynos9820_cl1_min_cl0_freq(worst);

			WRITE_ONCE(exynos9820_cl1_req_freq, worst);
			/* Pair with smp_mb() in cpu_pmu_offline() (Dekker). */
			smp_mb();
			WRITE_ONCE(exynos9820_cl1_ready, true);

			exynos9820_apply_cl0_min(req_cl0, true);
			if (req_cl0 &&
			    READ_ONCE(exynos9820_cl0_safe_freq) < req_cl0 &&
			    exynos9820_cl1_in_c2())
				kick_all_cpus_sync();
		} else if (val == CPUFREQ_POSTCHANGE) {
			u32 req_cl0 = exynos9820_cl1_min_cl0_freq(freqs->new);

			WRITE_ONCE(exynos9820_cl1_req_freq, freqs->new);
			smp_wmb();
			WRITE_ONCE(exynos9820_cl1_ready, true);

			exynos9820_apply_cl0_min(req_cl0, false);
		}
	}

	return NOTIFY_OK;
}

static struct notifier_block exynos9820_cpufreq_policy_nb = {
	.notifier_call = exynos9820_cpufreq_policy_cb,
};

static struct notifier_block exynos9820_cpufreq_trans_nb = {
	.notifier_call = exynos9820_cpufreq_trans_cb,
};

static void exynos9820_pmu_init(void)
{
	struct cpufreq_policy *pol;
	int ret;

	ret = cpufreq_register_notifier(&exynos9820_cpufreq_policy_nb,
					CPUFREQ_POLICY_NOTIFIER);
	if (ret) {
		pr_warn("exynos9820-pmu: cpufreq policy notifier failed: %d\n",
			ret);
		return;
	}

	ret = cpufreq_register_notifier(&exynos9820_cpufreq_trans_nb,
					CPUFREQ_TRANSITION_NOTIFIER);
	if (ret) {
		pr_warn("exynos9820-pmu: cpufreq transition notifier failed: %d\n",
			ret);
		cpufreq_unregister_notifier(&exynos9820_cpufreq_policy_nb,
					    CPUFREQ_POLICY_NOTIFIER);
		return;
	}

	pol = cpufreq_cpu_get(4);
	if (pol) {
		exynos9820_attach_cl1_policy(pol, true);
		cpufreq_cpu_put(pol);
	}

	pol = cpufreq_cpu_get(0);
	if (pol) {
		exynos9820_attach_cl0_policy(pol, true);
		cpufreq_cpu_put(pol);
	}
}
#else
static inline bool exynos9820_cl1_c2_allowed(void)
{
	return false;
}

static inline void exynos9820_pmu_init(void)
{
}
#endif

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

	regs->slot = slot;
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

	if (READ_ONCE(exynos9820_c2_group_owner[regs->group]) == (int)smp_processor_id())
		WRITE_ONCE(exynos9820_c2_group_owner[regs->group], -1);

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
		int owner = READ_ONCE(exynos9820_c2_group_owner[regs.group]);

		if (owner >= 0 && owner != (int)cpu)
			return -EBUSY;
		WRITE_ONCE(exynos9820_c2_group_owner[regs.group], cpu);
		if (regs.slot == 4 || regs.slot == 5) {
			/* Pair with smp_mb() in cpufreq notifiers (Dekker). */
			smp_mb();
			if (!exynos9820_cl1_c2_allowed()) {
				WRITE_ONCE(exynos9820_c2_group_owner[regs.group], -1);
				return -EBUSY;
			}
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
	if (!ret)
		return 0;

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
	.pmu_init = exynos9820_pmu_init,
	.cpu_pmu_offline = exynos9820_cpu_pmu_offline,
	.cpu_pmu_online = exynos9820_cpu_pmu_online,
};
