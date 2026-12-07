// SPDX-License-Identifier: GPL-2.0
//
// Exynos Generic power domain support.
//
// Copyright (c) 2012 Samsung Electronics Co., Ltd.
//		http://www.samsung.com
//
// Implementation of Exynos specific power domain control which is used in
// conjunction with runtime-pm. Support for both device-tree and non-device-tree
// based power domain support is included.

#include <linux/arm-smccc.h>
#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/err.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/pm_domain.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/pm_runtime.h>

#define SMC_CMD_PREPARE_PD_ONOFF	0x82000410
#define EXYNOS_GET_IN_PD_DOWN		0
#define EXYNOS_WAKEUP_PD_DOWN		1
#define RUNTIME_PM_TZPC_GROUP		2

/* Exynos9820 CMU_ISPPRE (0x17000000) & SYSREG_ISPPRE (0x17020000) offsets */
#define ISPPRE_MUX_BUS_USER		0x0100
#define ISPPRE_MUX_BUS_SEL		BIT(4)
#define ISPPRE_MUX_USER_BUSY		BIT(7)
#define ISPPRE_CTRL_OPTION		0x0800
#define ISPPRE_DIV_BUSP			0x1804
#define ISPPRE_DIV_BUSY			BIT(16)
#define ISPPRE_QCH_BASE			0x3020
#define ISPPRE_QCH_END			0x30bc
#define ISPPRE_QCH_COUNT		(((ISPPRE_QCH_END - ISPPRE_QCH_BASE) / 4) + 1)

#define SYSREG_ISPPRE_DRCG_EN		0x0104
#define SYSREG_ISPPRE_MEMCLK		0x0108
#define SYSREG_ISPPRE_MEMCLK_EN		BIT(0)

#define ISPPRE_POLL_SLEEP_US		10
#define ISPPRE_POLL_TIMEOUT_US		100000

struct exynos_pm_domain_config {
	/* Value for LOCAL_PWR_CFG and STATUS fields for each domain */
	u32 local_pwr_cfg;
	u32 poll_timeout_us;
	bool has_isppre_cmu;
};

struct exynos_isppre_save {
	bool valid;
	u32 mux_bus_user;
	u32 option;
	u32 div_busp;
	u32 qch[ISPPRE_QCH_COUNT];
	u32 sysreg_drcg;
	u32 sysreg_memclk;
};

/*
 * Exynos specific wrapper around the generic power domain
 */
struct exynos_pm_domain {
	void __iomem *base;
	void __iomem *cmu;
	void __iomem *sysreg;
	struct clk *bus_clk;
	struct generic_pm_domain pd;
	u32 local_pwr_cfg;
	u32 tzpc_addr;
	u32 poll_timeout_us;
	bool has_isppre_cmu;
	bool bus_clk_enabled;
	struct exynos_isppre_save isppre_save;
};

static int exynos_pd_tz_ctrl(u32 tzpc_addr, bool unlock)
{
	struct arm_smccc_res res;

	if (!tzpc_addr)
		return 0;

	arm_smccc_smc(SMC_CMD_PREPARE_PD_ONOFF,
		      unlock ? EXYNOS_WAKEUP_PD_DOWN : EXYNOS_GET_IN_PD_DOWN,
		      tzpc_addr, RUNTIME_PM_TZPC_GROUP,
		      0, 0, 0, 0, &res);

	return res.a0 ? -EACCES : 0;
}

static int exynos_pd_isppre_mux_set(struct exynos_pm_domain *pd, u32 val)
{
	u32 reg;
	int ret;

	writel_relaxed(val, pd->cmu + ISPPRE_MUX_BUS_USER);
	ret = readl_relaxed_poll_timeout(pd->cmu + ISPPRE_MUX_BUS_USER, reg,
					 !(reg & ISPPRE_MUX_USER_BUSY),
					 ISPPRE_POLL_SLEEP_US,
					 ISPPRE_POLL_TIMEOUT_US);
	if (ret)
		pr_err("Power domain %s mux (0x%08x) timed out (%d)\n",
		       pd->pd.name, reg, ret);
	return ret;
}

static void exynos_pd_isppre_save(struct exynos_pm_domain *pd)
{
	struct exynos_isppre_save *s = &pd->isppre_save;
	unsigned int i;

	s->div_busp = readl_relaxed(pd->cmu + ISPPRE_DIV_BUSP);
	s->mux_bus_user = readl_relaxed(pd->cmu + ISPPRE_MUX_BUS_USER);
	s->option = readl_relaxed(pd->cmu + ISPPRE_CTRL_OPTION);
	for (i = 0; i < ISPPRE_QCH_COUNT; i++)
		s->qch[i] = readl_relaxed(pd->cmu + ISPPRE_QCH_BASE + (i * 4));
	s->sysreg_drcg = readl_relaxed(pd->sysreg + SYSREG_ISPPRE_DRCG_EN);
	s->sysreg_memclk = readl_relaxed(pd->sysreg + SYSREG_ISPPRE_MEMCLK);
	s->valid = true;
}

static int exynos_pd_isppre_restore(struct exynos_pm_domain *pd)
{
	const struct exynos_isppre_save *s = &pd->isppre_save;
	unsigned int i;
	u32 val;
	int ret;

	if (!s->valid)
		return 0;

	writel_relaxed(s->sysreg_drcg, pd->sysreg + SYSREG_ISPPRE_DRCG_EN);
	val = readl_relaxed(pd->sysreg + SYSREG_ISPPRE_MEMCLK);
	val = (val & ~SYSREG_ISPPRE_MEMCLK_EN) |
	      (s->sysreg_memclk & SYSREG_ISPPRE_MEMCLK_EN);
	writel_relaxed(val, pd->sysreg + SYSREG_ISPPRE_MEMCLK);

	writel_relaxed(s->option, pd->cmu + ISPPRE_CTRL_OPTION);
	writel_relaxed(s->div_busp, pd->cmu + ISPPRE_DIV_BUSP);
	ret = readl_relaxed_poll_timeout(pd->cmu + ISPPRE_DIV_BUSP, val,
					 !(val & ISPPRE_DIV_BUSY),
					 ISPPRE_POLL_SLEEP_US,
					 ISPPRE_POLL_TIMEOUT_US);
	if (ret) {
		pr_err("Power domain %s div (0x%08x) timed out (%d)\n",
		       pd->pd.name, val, ret);
		return ret;
	}

	for (i = 0; i < ISPPRE_QCH_COUNT; i++)
		writel_relaxed(s->qch[i], pd->cmu + ISPPRE_QCH_BASE + (i * 4));

	ret = exynos_pd_isppre_mux_set(pd, s->mux_bus_user);
	if (ret)
		return ret;

	/* Ensure CMU/SYSREG restore writes complete before device access. */
	wmb();
	return 0;
}

static int exynos_pd_power(struct generic_pm_domain *domain, bool power_on)
{
	struct exynos_pm_domain *pd;
	void __iomem *base;
	u32 pwr, status;
	char *op;
	int ret;

	pd = container_of(domain, struct exynos_pm_domain, pd);
	base = pd->base;

	if (power_on) {
		if (pd->bus_clk && !pd->bus_clk_enabled) {
			ret = clk_enable(pd->bus_clk);
			if (ret)
				return ret;
			pd->bus_clk_enabled = true;
		}
	} else {
		if (pd->has_isppre_cmu) {
			exynos_pd_isppre_save(pd);
			ret = exynos_pd_isppre_mux_set(
				pd, pd->isppre_save.mux_bus_user &
				    ~ISPPRE_MUX_BUS_SEL);
			if (ret) {
				exynos_pd_isppre_mux_set(
					pd, pd->isppre_save.mux_bus_user);
				return ret;
			}
		}

		ret = exynos_pd_tz_ctrl(pd->tzpc_addr, false);
		if (ret) {
			pr_err("Power domain %s DTZPC lock failed (%d)\n",
			       domain->name, ret);
			if (pd->has_isppre_cmu)
				exynos_pd_isppre_mux_set(
					pd, pd->isppre_save.mux_bus_user);
			return ret;
		}
	}

	pwr = power_on ? pd->local_pwr_cfg : 0;
	writel_relaxed(pwr, base);

	ret = readl_relaxed_poll_timeout(base + 0x4, status,
					 (status & pd->local_pwr_cfg) == pwr,
					 90, pd->poll_timeout_us);
	if (ret) {
		op = power_on ? "enable" : "disable";
		pr_err("Power domain %s %s failed (status=0x%08x)\n",
		       domain->name, op, status);
		if (!power_on) {
			exynos_pd_tz_ctrl(pd->tzpc_addr, true);
			if (pd->has_isppre_cmu)
				exynos_pd_isppre_mux_set(
					pd, pd->isppre_save.mux_bus_user);
		} else if (pd->bus_clk && pd->bus_clk_enabled) {
			clk_disable(pd->bus_clk);
			pd->bus_clk_enabled = false;
		}
		return -ETIMEDOUT;
	}

	if (power_on) {
		ret = exynos_pd_tz_ctrl(pd->tzpc_addr, true);
		if (ret) {
			pr_err("Power domain %s DTZPC unlock failed (%d)\n",
			       domain->name, ret);
			return ret;
		}

		if (pd->has_isppre_cmu) {
			ret = exynos_pd_isppre_restore(pd);
			if (ret)
				return ret;
		}
	} else if (pd->bus_clk && pd->bus_clk_enabled) {
		clk_disable(pd->bus_clk);
		pd->bus_clk_enabled = false;
	}

	return 0;
}

static int exynos_pd_power_on(struct generic_pm_domain *domain)
{
	return exynos_pd_power(domain, true);
}

static int exynos_pd_power_off(struct generic_pm_domain *domain)
{
	return exynos_pd_power(domain, false);
}

static const struct exynos_pm_domain_config exynos4210_cfg = {
	.local_pwr_cfg		= 0x7,
	.poll_timeout_us	= 1000,
};

static const struct exynos_pm_domain_config exynos5433_cfg = {
	.local_pwr_cfg		= 0xf,
	.poll_timeout_us	= 1000,
};

static const struct exynos_pm_domain_config exynos9820_cfg = {
	.local_pwr_cfg		= 0x1,
	.poll_timeout_us	= 1000,
};

static const struct exynos_pm_domain_config exynos9820_isppre_cfg = {
	.local_pwr_cfg		= 0x1,
	.poll_timeout_us	= ISPPRE_POLL_TIMEOUT_US,
	.has_isppre_cmu		= true,
};

static const struct of_device_id exynos_pm_domain_of_match[] = {
	{
		.compatible = "samsung,exynos4210-pd",
		.data = &exynos4210_cfg,
	}, {
		.compatible = "samsung,exynos5433-pd",
		.data = &exynos5433_cfg,
	}, {
		.compatible = "samsung,exynos9820-pd",
		.data = &exynos9820_cfg,
	}, {
		.compatible = "samsung,exynos9820-isppre-pd",
		.data = &exynos9820_isppre_cfg,
	},
	{ },
};

static const char *exynos_get_domain_name(struct device *dev,
					  struct device_node *node)
{
	const char *name;

	if (of_property_read_string(node, "label", &name) < 0)
		name = kbasename(node->full_name);
	return devm_kstrdup_const(dev, name, GFP_KERNEL);
}

static bool exynos_pd_should_keep_on(struct device_node *np)
{
	struct resource res;

	if (!of_device_is_compatible(np, "samsung,exynos9820-pd") ||
	    of_address_to_resource(np, 0, &res))
		return false;

	if (IS_ENABLED(CONFIG_SND_SOC_S10_ABOX_SESSION) &&
	    of_machine_is_compatible("samsung,beyond2lte") &&
	    res.start == 0x15861900)
		return true;

	/* Diagnostic bisect (#331): hold pd_g2d always-on while cmu_g2d/smfc run. */
	if (of_machine_is_compatible("samsung,beyond2lte") &&
	    res.start == 0x15862300)
		return true;

	/*
	 * Legacy fallback when running an older DTB without
	 * samsung,exynos9820-isppre-pd CMU save/restore support.
	 */
	if (!of_device_is_compatible(np, "samsung,exynos9820-isppre-pd") &&
	    IS_ENABLED(CONFIG_S10_ISPPRE_HOLD) &&
	    (of_machine_is_compatible("samsung,beyond2lte") ||
	     of_machine_is_compatible("samsung,beyond1lte")) &&
	    res.start == 0x15862500)
		return true;

	return false;
}

static int exynos_pd_probe(struct platform_device *pdev)
{
	const struct exynos_pm_domain_config *pm_domain_cfg;
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct of_phandle_args child, parent;
	struct exynos_pm_domain *pd;
	bool guarded = false;
	int on, ret;

	pm_domain_cfg = of_device_get_match_data(dev);
	pd = devm_kzalloc(dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	pd->pd.name = exynos_get_domain_name(dev, np);
	if (!pd->pd.name)
		return -ENOMEM;

	pd->base = of_iomap(np, 0);
	if (!pd->base)
		return -ENODEV;

	pd->pd.power_off = exynos_pd_power_off;
	pd->pd.power_on = exynos_pd_power_on;
	pd->local_pwr_cfg = pm_domain_cfg->local_pwr_cfg;
	pd->poll_timeout_us = pm_domain_cfg->poll_timeout_us ?: 1000;
	pd->has_isppre_cmu = pm_domain_cfg->has_isppre_cmu;
	of_property_read_u32(np, "samsung,tzpc-addr", &pd->tzpc_addr);

	if (pd->has_isppre_cmu) {
		pd->bus_clk = devm_clk_get_optional(dev, "bus");
		if (IS_ERR(pd->bus_clk)) {
			ret = PTR_ERR(pd->bus_clk);
			goto err_unmap;
		}
		pd->cmu = of_iomap(np, 1);
		pd->sysreg = of_iomap(np, 2);
		if (!pd->cmu || !pd->sysreg) {
			ret = -ENODEV;
			goto err_unmap;
		}
		if (pd->bus_clk) {
			ret = clk_prepare(pd->bus_clk);
			if (ret)
				goto err_unmap;
		}
	}

	/*
	 * Some Samsung platforms with bootloaders turning on the splash-screen
	 * and handing it over to the kernel, requires the power-domains to be
	 * reset during boot.
	 */
	if (IS_ENABLED(CONFIG_ARM) &&
	    of_device_is_compatible(np, "samsung,exynos4210-pd"))
		exynos_pd_power_off(&pd->pd);

	on = readl_relaxed(pd->base + 0x4) & pd->local_pwr_cfg;

	if (on && pd->bus_clk) {
		ret = clk_enable(pd->bus_clk);
		if (ret)
			goto err_unprepare;
		pd->bus_clk_enabled = true;
	}

	if (exynos_pd_should_keep_on(np)) {
		if (!on) {
			ret = exynos_pd_power_on(&pd->pd);
			if (ret)
				goto err_disable_clk;
			on = true;
		}
		pd->pd.flags |= GENPD_FLAG_ALWAYS_ON;
		guarded = true;
	}

	ret = pm_genpd_init(&pd->pd, NULL, !on);
	if (guarded && ret)
		goto err_disable_clk;
	ret = of_genpd_add_provider_simple(np, &pd->pd);

	if (ret == 0 && of_parse_phandle_with_args(np, "power-domains",
				      "#power-domain-cells", 0, &parent) == 0) {
		child.np = np;
		child.args_count = 0;

		if (of_genpd_add_subdomain(&parent, &child))
			pr_warn("%pOF failed to add subdomain: %pOF\n",
				parent.np, child.np);
		else
			pr_info("%pOF has as child subdomain: %pOF.\n",
				parent.np, child.np);
	}

	pm_runtime_enable(dev);
	return ret;

err_disable_clk:
	if (pd->bus_clk_enabled) {
		clk_disable(pd->bus_clk);
		pd->bus_clk_enabled = false;
	}
err_unprepare:
	if (pd->bus_clk)
		clk_unprepare(pd->bus_clk);
err_unmap:
	if (pd->sysreg)
		iounmap(pd->sysreg);
	if (pd->cmu)
		iounmap(pd->cmu);
	iounmap(pd->base);
	return ret;
}

static struct platform_driver exynos_pd_driver = {
	.probe	= exynos_pd_probe,
	.driver	= {
		.name		= "exynos-pd",
		.of_match_table	= exynos_pm_domain_of_match,
		.suppress_bind_attrs = true,
	}
};

static __init int exynos4_pm_init_power_domain(void)
{
	return platform_driver_register(&exynos_pd_driver);
}
core_initcall(exynos4_pm_init_power_domain);
