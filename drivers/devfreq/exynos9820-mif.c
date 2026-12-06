// SPDX-License-Identifier: GPL-2.0-only
/*
 * Exynos9820 MIF (Memory Interface) DEVFREQ driver using hardware UM/PPC
 * memory-bus utilization counters and ACPM DVFS clock scaling.
 *
 * PPC register layout and sampling sequence derived from LineageOS
 * android_kernel_samsung_exynos9820 drivers/devfreq/exynos/exynos-ppc.c
 * (GPL-2.0-only).
 */

#include <linux/clk.h>
#include <linux/devfreq.h>
#include <linux/io.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>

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
	struct devfreq_dev_profile profile;
	struct devfreq_simple_ondemand_data ondemand;
	struct mutex lock;
	unsigned long init_rate;
	unsigned long curr_freq;
	unsigned int num_ppcs;
	void __iomem *ppcs[] __counted_by(num_ppcs);
};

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
	if (mif->curr_freq == target_freq) {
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

static void exynos9820_mif_cleanup(void *data)
{
	struct exynos9820_mif *mif = data;
	unsigned int i;

	for (i = 0; i < mif->num_ppcs; i++)
		exynos9820_ppc_clear(mif->ppcs[i]);

	if (mif->init_rate)
		clk_set_rate(mif->clk, mif->init_rate);
}

static int exynos9820_mif_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct exynos9820_mif *mif;
	unsigned int i, num_ppcs = 0;
	int ret;

	for (i = 0; i < pdev->num_resources; i++) {
		if (resource_type(&pdev->resource[i]) == IORESOURCE_MEM)
			num_ppcs++;
	}
	if (!num_ppcs)
		return -EINVAL;

	mif = devm_kzalloc(dev, struct_size(mif, ppcs, num_ppcs), GFP_KERNEL);
	if (!mif)
		return -ENOMEM;

	mif->dev = dev;
	mif->num_ppcs = num_ppcs;
	mutex_init(&mif->lock);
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

	dev_info(dev, "Exynos9820 MIF devfreq ready (%u PPC monitors, initial %lu MHz)\n",
		 mif->num_ppcs, mif->curr_freq / 1000000);

	return 0;
}

static void exynos9820_mif_shutdown(struct platform_device *pdev)
{
	struct exynos9820_mif *mif = platform_get_drvdata(pdev);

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
