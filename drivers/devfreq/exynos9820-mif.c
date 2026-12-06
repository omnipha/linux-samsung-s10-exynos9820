// SPDX-License-Identifier: GPL-2.0-only
/*
 * Exynos9820 MIF (Memory Interface) DEVFREQ driver using hardware UM/PPC
 * memory-bus utilization counters, ACPM DVFS clock scaling, and CPU/GPU
 * minimum frequency floor constraints.
 *
 * PPC register layout and sampling sequence derived from LineageOS
 * android_kernel_samsung_exynos9820 drivers/devfreq/exynos/exynos-ppc.c
 * (GPL-2.0-only). CPU and GPU MIF floor constraints derived from LineageOS
 * exynos9820.dts (dm-constraints) and exynos9820-mali_common.dtsi.
 */

#include <linux/clk.h>
#include <linux/cpufreq.h>
#include <linux/devfreq.h>
#include <linux/io.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>
#include <linux/pm_qos.h>
#include <linux/pm_runtime.h>

#define PPC_PMNC		0x0004
#define PPC_CNTENS		0x0008
#define PPC_CNTENC		0x000c
#define PPC_PMCNT		0x0034
#define PPC_CCNT		0x0048

#define PPC_BIT_CHVALUE		(BIT(31) | BIT(0))
#define PPC_BIT_REGVALUE	BIT(24)
#define PPC_BIT_RESETALL	(BIT(2) | BIT(1))
#define PPC_BIT_GLBCNTEN	BIT(0)

#define EXYNOS9820_MIF_POLL_MS		50
#define EXYNOS9820_MIF_UPTHRESHOLD	60
#define EXYNOS9820_MIF_DOWNDIFF		10

struct exynos9820_mif {
	struct device *dev;
	struct clk *clk;
	struct devfreq *devfreq;
	struct devfreq *gpu_devfreq;
	struct devfreq_dev_profile profile;
	struct devfreq_simple_ondemand_data ondemand;
	struct dev_pm_qos_request cpu_qos_req;
	struct dev_pm_qos_request gpu_qos_req;
	struct notifier_block cpufreq_policy_nb;
	struct notifier_block cpufreq_trans_nb;
	struct notifier_block gpu_trans_nb;
	struct mutex lock;
	struct mutex qos_lock;
	u32 cl1_freq_khz;
	u32 cl2_freq_khz;
	u32 cpu_qos_khz;
	u32 gpu_qos_khz;
	bool cpu_qos_active;
	bool gpu_qos_active;
	bool constraints_registered;
	bool inactive;
	unsigned long init_rate;
	unsigned long curr_freq;
	unsigned int num_ppcs;
	void __iomem *ppcs[] __counted_by(num_ppcs);
};

static u32 exynos9820_cl1_min_mif_khz(u32 cl1_khz)
{
	if (cl1_khz >= 2314000)
		return 2093000;
	if (cl1_khz >= 1898000)
		return 1352000;
	return 0;
}

static u32 exynos9820_cl2_min_mif_khz(u32 cl2_khz)
{
	if (cl2_khz >= 2236000)
		return 2093000;
	if (cl2_khz >= 1820000)
		return 1794000;
	if (cl2_khz >= 1378000)
		return 1352000;
	return 0;
}

static u32 exynos9820_gpu_min_mif_khz(unsigned long gpu_hz)
{
	if (gpu_hz >= 650000000UL)
		return 2093000;
	if (gpu_hz >= 572000000UL)
		return 1794000;
	if (gpu_hz >= 377000000UL)
		return 1352000;
	if (gpu_hz >= 325000000UL)
		return 1014000;
	if (gpu_hz >= 156000000UL)
		return 676000;
	return 0;
}

static void exynos9820_mif_update_cpu_qos(struct exynos9820_mif *mif)
{
	u32 req_khz;

	lockdep_assert_held(&mif->qos_lock);

	if (!mif->cpu_qos_active)
		return;

	req_khz = max(exynos9820_cl1_min_mif_khz(mif->cl1_freq_khz),
		      exynos9820_cl2_min_mif_khz(mif->cl2_freq_khz));
	if (req_khz == mif->cpu_qos_khz)
		return;

	if (!dev_pm_qos_update_request(&mif->cpu_qos_req, req_khz))
		mif->cpu_qos_khz = req_khz;
}

static void exynos9820_mif_update_gpu_qos(struct exynos9820_mif *mif,
					  unsigned long gpu_hz)
{
	u32 req_khz = exynos9820_gpu_min_mif_khz(gpu_hz);

	if (!mif->gpu_qos_active)
		return;

	mutex_lock(&mif->qos_lock);
	if (req_khz != mif->gpu_qos_khz) {
		if (!dev_pm_qos_update_request(&mif->gpu_qos_req, req_khz))
			mif->gpu_qos_khz = req_khz;
	}
	mutex_unlock(&mif->qos_lock);
}

static int exynos9820_mif_cpufreq_policy_cb(struct notifier_block *nb,
					    unsigned long val, void *data)
{
	struct exynos9820_mif *mif = container_of(nb, struct exynos9820_mif,
						  cpufreq_policy_nb);
	struct cpufreq_policy *policy = data;
	u32 freq = 0;

	if (val != CPUFREQ_CREATE_POLICY && val != CPUFREQ_REMOVE_POLICY)
		return NOTIFY_OK;

	if (val == CPUFREQ_CREATE_POLICY)
		freq = policy->cur;

	mutex_lock(&mif->qos_lock);
	if (cpumask_test_cpu(4, policy->cpus))
		mif->cl1_freq_khz = freq;
	else if (cpumask_test_cpu(6, policy->cpus))
		mif->cl2_freq_khz = freq;
	exynos9820_mif_update_cpu_qos(mif);
	mutex_unlock(&mif->qos_lock);

	return NOTIFY_OK;
}

static int exynos9820_mif_cpufreq_trans_cb(struct notifier_block *nb,
					   unsigned long val, void *data)
{
	struct exynos9820_mif *mif = container_of(nb, struct exynos9820_mif,
						  cpufreq_trans_nb);
	struct cpufreq_freqs *freqs = data;
	struct cpufreq_policy *policy = freqs->policy;
	u32 target_khz;

	if (val == CPUFREQ_PRECHANGE)
		target_khz = max(freqs->old, freqs->new);
	else if (val == CPUFREQ_POSTCHANGE)
		target_khz = freqs->new;
	else
		return NOTIFY_OK;

	if (!cpumask_test_cpu(4, policy->cpus) &&
	    !cpumask_test_cpu(6, policy->cpus))
		return NOTIFY_OK;

	mutex_lock(&mif->qos_lock);
	if (cpumask_test_cpu(4, policy->cpus))
		mif->cl1_freq_khz = target_khz;
	else
		mif->cl2_freq_khz = target_khz;
	exynos9820_mif_update_cpu_qos(mif);
	mutex_unlock(&mif->qos_lock);

	return NOTIFY_OK;
}

static int exynos9820_mif_gpu_trans_cb(struct notifier_block *nb,
				       unsigned long val, void *data)
{
	struct exynos9820_mif *mif = container_of(nb, struct exynos9820_mif,
						  gpu_trans_nb);
	struct devfreq_freqs *freqs = data;

	if (val == DEVFREQ_PRECHANGE)
		exynos9820_mif_update_gpu_qos(mif, max(freqs->old, freqs->new));
	else if (val == DEVFREQ_POSTCHANGE)
		exynos9820_mif_update_gpu_qos(mif, freqs->new);

	return NOTIFY_OK;
}

static void exynos9820_ppc_init(void __iomem *base)
{
	writel_relaxed(PPC_BIT_REGVALUE | PPC_BIT_RESETALL, base + PPC_PMNC);
	writel_relaxed(PPC_BIT_CHVALUE, base + PPC_CNTENS);
	writel_relaxed(PPC_BIT_REGVALUE | PPC_BIT_GLBCNTEN, base + PPC_PMNC);
}

static void exynos9820_ppc_restart(void __iomem *base)
{
	writel_relaxed(PPC_BIT_REGVALUE | PPC_BIT_RESETALL, base + PPC_PMNC);
	writel_relaxed(PPC_BIT_REGVALUE | PPC_BIT_GLBCNTEN, base + PPC_PMNC);
}

static void exynos9820_ppc_stop(void __iomem *base)
{
	writel_relaxed(PPC_BIT_REGVALUE, base + PPC_PMNC);
}

static void exynos9820_ppc_clear(void __iomem *base)
{
	writel_relaxed(PPC_BIT_RESETALL, base + PPC_PMNC);
	writel_relaxed(PPC_BIT_CHVALUE, base + PPC_CNTENC);
}

static int exynos9820_mif_target(struct device *dev, unsigned long *freq,
				 u32 flags)
{
	struct exynos9820_mif *mif = dev_get_drvdata(dev);
	struct dev_pm_opp *opp;
	unsigned long target_freq;
	int ret;

	opp = devfreq_recommended_opp(dev, freq, flags);
	if (IS_ERR(opp))
		return PTR_ERR(opp);

	target_freq = dev_pm_opp_get_freq(opp);
	dev_pm_opp_put(opp);
	*freq = target_freq;

	mutex_lock(&mif->lock);
	if (mif->inactive || mif->curr_freq == target_freq) {
		mutex_unlock(&mif->lock);
		return 0;
	}

	ret = clk_set_rate(mif->clk, target_freq);
	if (!ret)
		mif->curr_freq = target_freq;
	mutex_unlock(&mif->lock);

	return ret;
}

static int exynos9820_mif_get_dev_status(struct device *dev,
					 struct devfreq_dev_status *stat)
{
	struct exynos9820_mif *mif = dev_get_drvdata(dev);
	u32 best_pmcnt = 0;
	u32 best_ccnt = 0;
	unsigned int i;

	mutex_lock(&mif->lock);
	if (mif->inactive) {
		stat->current_frequency = mif->curr_freq;
		stat->busy_time = 0;
		stat->total_time = 1;
		mutex_unlock(&mif->lock);
		return 0;
	}

	for (i = 0; i < mif->num_ppcs; i++)
		exynos9820_ppc_stop(mif->ppcs[i]);

	for (i = 0; i < mif->num_ppcs; i++) {
		u32 ccnt = readl_relaxed(mif->ppcs[i] + PPC_CCNT);
		u32 pmcnt = readl_relaxed(mif->ppcs[i] + PPC_PMCNT);

		if (pmcnt > best_pmcnt || (!best_ccnt && ccnt)) {
			best_pmcnt = pmcnt;
			best_ccnt = ccnt;
		}
	}

	for (i = 0; i < mif->num_ppcs; i++)
		exynos9820_ppc_restart(mif->ppcs[i]);

	stat->current_frequency = mif->curr_freq;
	mutex_unlock(&mif->lock);

	while (best_pmcnt >= BIT(24) || best_ccnt >= BIT(24)) {
		best_pmcnt >>= 1;
		best_ccnt >>= 1;
	}

	stat->busy_time = best_pmcnt;
	stat->total_time = best_ccnt;

	return 0;
}

static void exynos9820_mif_constraints_exit(void *data)
{
	struct exynos9820_mif *mif = data;

	if (!mif->constraints_registered)
		return;
	mif->constraints_registered = false;

	if (mif->gpu_devfreq) {
		devfreq_unregister_notifier(mif->gpu_devfreq,
					    &mif->gpu_trans_nb,
					    DEVFREQ_TRANSITION_NOTIFIER);
		mif->gpu_devfreq = NULL;
	}

	cpufreq_unregister_notifier(&mif->cpufreq_trans_nb,
				    CPUFREQ_TRANSITION_NOTIFIER);
	cpufreq_unregister_notifier(&mif->cpufreq_policy_nb,
				    CPUFREQ_POLICY_NOTIFIER);

	mutex_lock(&mif->qos_lock);
	if (mif->gpu_qos_active) {
		dev_pm_qos_remove_request(&mif->gpu_qos_req);
		mif->gpu_qos_active = false;
	}
	if (mif->cpu_qos_active) {
		dev_pm_qos_remove_request(&mif->cpu_qos_req);
		mif->cpu_qos_active = false;
	}
	mutex_unlock(&mif->qos_lock);
}

static int exynos9820_mif_constraints_init(struct exynos9820_mif *mif,
					   struct devfreq *gpu_df)
{
	struct cpufreq_policy *pol;
	unsigned long gpu_hz = 0;
	int ret;

	ret = dev_pm_qos_add_request(mif->dev, &mif->cpu_qos_req,
				     DEV_PM_QOS_MIN_FREQUENCY, 0);
	if (ret < 0)
		return ret;
	mif->cpu_qos_active = true;

	if (gpu_df) {
		ret = dev_pm_qos_add_request(mif->dev, &mif->gpu_qos_req,
					     DEV_PM_QOS_MIN_FREQUENCY, 0);
		if (ret < 0)
			goto err_rm_cpu_qos;
		mif->gpu_qos_active = true;
		mif->gpu_devfreq = gpu_df;
	}

	mif->cpufreq_policy_nb.notifier_call = exynos9820_mif_cpufreq_policy_cb;
	mif->cpufreq_trans_nb.notifier_call = exynos9820_mif_cpufreq_trans_cb;
	mif->gpu_trans_nb.notifier_call = exynos9820_mif_gpu_trans_cb;

	ret = cpufreq_register_notifier(&mif->cpufreq_policy_nb,
					CPUFREQ_POLICY_NOTIFIER);
	if (ret)
		goto err_rm_gpu_qos;

	ret = cpufreq_register_notifier(&mif->cpufreq_trans_nb,
					CPUFREQ_TRANSITION_NOTIFIER);
	if (ret)
		goto err_unreg_policy;

	if (mif->gpu_devfreq) {
		ret = devfreq_register_notifier(mif->gpu_devfreq,
						&mif->gpu_trans_nb,
						DEVFREQ_TRANSITION_NOTIFIER);
		if (ret)
			goto err_unreg_trans;
	}

	mif->constraints_registered = true;

	mutex_lock(&mif->qos_lock);
	pol = cpufreq_cpu_get(4);
	if (pol) {
		mif->cl1_freq_khz = pol->cur;
		cpufreq_cpu_put(pol);
	}
	pol = cpufreq_cpu_get(6);
	if (pol) {
		mif->cl2_freq_khz = pol->cur;
		cpufreq_cpu_put(pol);
	}
	exynos9820_mif_update_cpu_qos(mif);
	mutex_unlock(&mif->qos_lock);

	if (mif->gpu_devfreq) {
		if (!pm_runtime_suspended(mif->gpu_devfreq->dev.parent))
			gpu_hz = mif->gpu_devfreq->previous_freq;
		exynos9820_mif_update_gpu_qos(mif, gpu_hz);
	}

	return devm_add_action_or_reset(mif->dev,
					exynos9820_mif_constraints_exit, mif);

err_unreg_trans:
	cpufreq_unregister_notifier(&mif->cpufreq_trans_nb,
				    CPUFREQ_TRANSITION_NOTIFIER);
err_unreg_policy:
	cpufreq_unregister_notifier(&mif->cpufreq_policy_nb,
				    CPUFREQ_POLICY_NOTIFIER);
err_rm_gpu_qos:
	if (mif->gpu_qos_active) {
		dev_pm_qos_remove_request(&mif->gpu_qos_req);
		mif->gpu_qos_active = false;
	}
	mif->gpu_devfreq = NULL;
err_rm_cpu_qos:
	if (mif->cpu_qos_active) {
		dev_pm_qos_remove_request(&mif->cpu_qos_req);
		mif->cpu_qos_active = false;
	}
	return ret;
}

static void exynos9820_mif_cleanup(void *data)
{
	struct exynos9820_mif *mif = data;
	unsigned int i;

	mutex_lock(&mif->lock);
	mif->inactive = true;
	for (i = 0; i < mif->num_ppcs; i++)
		exynos9820_ppc_clear(mif->ppcs[i]);

	if (mif->init_rate && mif->curr_freq != mif->init_rate) {
		if (!clk_set_rate(mif->clk, mif->init_rate))
			mif->curr_freq = mif->init_rate;
	}
	mutex_unlock(&mif->lock);
}

static struct devfreq *exynos9820_mif_find_gpu_devfreq(struct device *dev)
{
	struct device_node *np;
	struct devfreq *gpu_df;
	bool avail;

	np = of_parse_phandle(dev->of_node, "devfreq", 0);
	if (!np)
		return NULL;

	avail = of_device_is_available(np);
	of_node_put(np);
	if (!avail)
		return NULL;

	gpu_df = devfreq_get_devfreq_by_phandle(dev, "devfreq", 0);
	if (gpu_df == ERR_PTR(-ENODEV))
		return ERR_PTR(-EPROBE_DEFER);

	return gpu_df;
}

static int exynos9820_mif_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct exynos9820_mif *mif;
	struct devfreq *gpu_df;
	unsigned int i, num_ppcs = 0;
	int ret;

	for (i = 0; i < pdev->num_resources; i++) {
		if (resource_type(&pdev->resource[i]) == IORESOURCE_MEM)
			num_ppcs++;
	}
	if (!num_ppcs)
		return -EINVAL;

	gpu_df = exynos9820_mif_find_gpu_devfreq(dev);
	if (IS_ERR(gpu_df))
		return dev_err_probe(dev, PTR_ERR(gpu_df),
				     "waiting for GPU devfreq\n");

	mif = devm_kzalloc(dev, struct_size(mif, ppcs, num_ppcs), GFP_KERNEL);
	if (!mif)
		return -ENOMEM;

	mif->dev = dev;
	mif->num_ppcs = num_ppcs;
	mutex_init(&mif->lock);
	mutex_init(&mif->qos_lock);
	platform_set_drvdata(pdev, mif);

	for (i = 0; i < num_ppcs; i++) {
		mif->ppcs[i] = devm_platform_ioremap_resource(pdev, i);
		if (IS_ERR(mif->ppcs[i]))
			return PTR_ERR(mif->ppcs[i]);
	}

	mif->clk = devm_clk_get(dev, "mif");
	if (IS_ERR(mif->clk))
		return dev_err_probe(dev, PTR_ERR(mif->clk),
				     "failed to get mif clock\n");

	ret = devm_pm_opp_of_add_table(dev);
	if (ret)
		return dev_err_probe(dev, ret, "failed to add OPP table\n");

	mif->init_rate = clk_get_rate(mif->clk);
	if (!mif->init_rate) {
		struct dev_pm_opp *opp;
		unsigned long max_freq = ULONG_MAX;

		opp = dev_pm_opp_find_freq_floor(dev, &max_freq);
		if (IS_ERR(opp))
			return PTR_ERR(opp);
		mif->init_rate = dev_pm_opp_get_freq(opp);
		dev_pm_opp_put(opp);
	}
	mif->curr_freq = mif->init_rate;

	for (i = 0; i < mif->num_ppcs; i++)
		exynos9820_ppc_init(mif->ppcs[i]);

	/* Register cleanup before devm_devfreq_add_device so polling stops first on remove. */
	ret = devm_add_action_or_reset(dev, exynos9820_mif_cleanup, mif);
	if (ret)
		return ret;

	mif->profile.initial_freq = mif->curr_freq;
	mif->profile.polling_ms = EXYNOS9820_MIF_POLL_MS;
	mif->profile.target = exynos9820_mif_target;
	mif->profile.get_dev_status = exynos9820_mif_get_dev_status;

	mif->ondemand.upthreshold = EXYNOS9820_MIF_UPTHRESHOLD;
	mif->ondemand.downdifferential = EXYNOS9820_MIF_DOWNDIFF;

	mif->devfreq = devm_devfreq_add_device(dev, &mif->profile,
					       DEVFREQ_GOV_SIMPLE_ONDEMAND,
					       &mif->ondemand);
	if (IS_ERR(mif->devfreq))
		return dev_err_probe(dev, PTR_ERR(mif->devfreq),
				     "failed to add devfreq device\n");

	ret = exynos9820_mif_constraints_init(mif, gpu_df);
	if (ret)
		return dev_err_probe(dev, ret,
				     "failed to register CPU/GPU MIF constraints\n");

	dev_info(dev, "Exynos9820 MIF devfreq ready (%u PPC monitors, initial %lu MHz%s)\n",
		 mif->num_ppcs, mif->curr_freq / 1000000,
		 gpu_df ? ", CPU+GPU coupled" : ", CPU coupled");

	return 0;
}

static void exynos9820_mif_shutdown(struct platform_device *pdev)
{
	struct exynos9820_mif *mif = platform_get_drvdata(pdev);

	exynos9820_mif_constraints_exit(mif);
	if (mif->devfreq)
		devfreq_suspend_device(mif->devfreq);
	exynos9820_mif_cleanup(mif);
}

static const struct of_device_id exynos9820_mif_of_match[] = {
	{ .compatible = "samsung,exynos9820-mif-devfreq" },
	{ }
};
MODULE_DEVICE_TABLE(of, exynos9820_mif_of_match);

static struct platform_driver exynos9820_mif_driver = {
	.probe = exynos9820_mif_probe,
	.shutdown = exynos9820_mif_shutdown,
	.driver = {
		.name = "exynos9820-mif-devfreq",
		.of_match_table = exynos9820_mif_of_match,
	},
};
module_platform_driver(exynos9820_mif_driver);

MODULE_DESCRIPTION("Exynos9820 MIF DEVFREQ driver");
MODULE_LICENSE("GPL");
