// SPDX-License-Identifier: GPL-2.0-only
/*
 * Samsung Exynos9820/9825 G3D (Mali-G76) power domain.
 *
 * The G3D block consists of the Mali GPU core ("embedded_g3d") inside the
 * outer G3D power domain.  The CMU_G3D clock controller (0x18400000) lives
 * in the same domain, so its muxes and gates are programmed here after the
 * PMU sequence brings the domain up and EL3 unlocks DTZPC.
 *
 * After power-on, the GPU core clock is routed from the always-running
 * CMU_TOP G3D switch clock (PLL_SHARED2) so Mali registers are immediately
 * clocked before ACPM DVFS reprograms PLL_G3D:
 *
 *   PLL_SHARED2 -> gout_cmu_g3d_switch -> dout_cmu_g3d_switch
 *     -> mout_cmu_g3d_switch_user -> mout_clk_g3d_busd
 *     -> dout_clk_g3d_busd -> mout_cmu_embedded_g3d_user -> GPU leaf gate
 *
 * PLL_G3D is enabled first as required by the vendor power-on sequence.
 * PMU and CMU register sequences are taken from the Samsung SM-N975F
 * (exynos9825) OSS pmucal/cmucal tables, which match exynos9820.
 *
 * Based on the G3D power-domain driver from
 * EithanAsulin/exynos-9825-mainline-linux (commit 796981b62241).
 */

#include <linux/arm-smccc.h>
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/regmap.h>
#include <linux/sizes.h>
#include <linux/soc/samsung/exynos-pmu.h>

/* PMU (0x15860000) register offsets */
#define PMU_EMBEDDED_G3D_CONFIGURATION		0x2100
#define PMU_EMBEDDED_G3D_STATUS			0x2104
#define PMU_EMBEDDED_G3D_OUT			0x2120
#define PMU_G3D_CONFIGURATION			0x2380
#define PMU_G3D_STATUS				0x2384

#define PMU_LOCAL_PWR_CFG			BIT(0)
#define PMU_EMBEDDED_G3D_OUT_EN			BIT(1)

/*
 * PMU_ALIVE registers that are shared with other masters (CP etc.) are
 * modified through the atomic set/clear aliases (offset | 0xc000 / 0x8000).
 */
#define PMU_ATOMIC_SET(off)			((off) | 0xc000)

/*
 * DTZPC unlock: after powering the domain, the secure monitor must open the
 * G3D block's TZPC so the non-secure world can program CMU_G3D.  Mirrors the
 * vendor exynos_pd_tz_restore() call (SMC_CMD_PREPARE_PD_ONOFF with the
 * need_smc value from the vendor pd-embedded_g3d DT node).
 */
#define SMC_CMD_PREPARE_PD_ONOFF		0x82000410
#define EXYNOS_WAKEUP_PD_DOWN			1
#define RUNTIME_PM_TZPC_GROUP			2
#define EMBEDDED_G3D_TZPC_ADDR			0x18410204

/* CMU_G3D (0x18400000) register offsets */
#define CMU_MUX_EMBEDDED_G3D_USER		0x0100
#define CMU_MUX_G3D_BUS_USER			0x0120
#define CMU_MUX_G3D_SWITCH_USER			0x0140
#define CMU_MUX_CLK_G3D_BUSD			0x1000
#define CMU_DIV_CLK_G3D_BUSD			0x1800
#define CMU_DIV_CLK_G3D_BUSP			0x1804
#define CMU_GATE_G3D_CMU_G3D_PCLK		0x2000
#define CMU_GATE_GPU_CLK			0x2004
#define CMU_GATE_HPM_G3D0			0x2008
#define CMU_GATE_RSTNSYNC_G3D_OSCCLK		0x200c
#define CMU_GATE_ASB_QE_G3D0			0x2014
#define CMU_GATE_ASB_QE_G3D1			0x2018
#define CMU_GATE_ASB_QE_G3D2			0x201c
#define CMU_GATE_ASB_QE_G3D3			0x2020
#define CMU_GATE_ASB_PPMU_G3D0			0x2024
#define CMU_GATE_ASB_PPMU_G3D1			0x2028
#define CMU_GATE_ASB_PPMU_G3D2			0x202c
#define CMU_GATE_ASB_PPMU_G3D3			0x2030
#define CMU_GATE_AXI2APB_G3D			0x2034
#define CMU_GATE_BUSIF_HPMG3D			0x2038
#define CMU_GATE_D_TZPC_G3D			0x203c
#define CMU_GATE_GRAY2BIN_G3D			0x2040
#define CMU_GATE_LHM_AXI_G3DSFR			0x2044
#define CMU_GATE_LHM_AXI_P_G3D			0x2048
#define CMU_GATE_LHS_AXI_G3DSFR			0x204c
#define CMU_GATE_RSTNSYNC_G3D_BUSP		0x2050
#define CMU_GATE_SYSREG_G3D			0x2054
#define CMU_GATE_VGEN_LITE_G3D			0x2058
#define CMU_GATE_XIU_P_G3D			0x205c
#define CMU_QCH_BUSIF_HPMG3D			0x303c

#define GATE_ENABLE				BIT(21)
#define GATE_MANUAL				BIT(20)
#define MUX_SEL					BIT(4)
#define MUX_BUSD_SEL				BIT(0)
#define QCH_ENABLE				BIT(2)

/*
 * CMU user muxes report busy on bit 7 (cmucal-sfr.c *_USER_BUSY); the
 * CLK_CON_MUX_*_BUSD mux and the dividers use bit 16.
 */
#define MUX_USER_BUSY				BIT(7)
#define BUSY					BIT(16)

/*
 * PLL_G3D lives in the always-on CMU_TOP block (0x1a240000); the vendor
 * pmucal enables it first in the G3D power-on sequence even though the
 * core clock initially runs from the G3D_SWITCH path.
 */
#define PLL_G3D_BASE				0x1a240000
#define PLL_CON0_PLL_G3D			0x0140
#define PLL_CON1_PLL_G3D			0x0144
#define PLL_CON2_PLL_G3D			0x0148
#define PLL_G3D_ON_CON2				0x30000003
#define PLL_CON0_MUX_SEL			BIT(4)

#define POLL_SLEEP_US				10
#define POLL_TIMEOUT_US				10000

static bool allow_power_off;
module_param(allow_power_off, bool, 0444);
MODULE_PARM_DESC(allow_power_off,
		 "Allow runtime G3D power-off (experimental, default=N)");

struct exynos9820_g3d_pd {
	struct generic_pm_domain genpd;
	struct device *dev;
	struct regmap *pmu;
	void __iomem *cmu;
	void __iomem *pll_top;
};

static void exynos9820_g3d_cmu_gates(struct exynos9820_g3d_pd *pd, bool on)
{
	static const u32 gates[] = {
		CMU_GATE_G3D_CMU_G3D_PCLK,
		CMU_GATE_GPU_CLK,
		CMU_GATE_HPM_G3D0,
		CMU_GATE_RSTNSYNC_G3D_OSCCLK,
		CMU_GATE_ASB_QE_G3D0,
		CMU_GATE_ASB_QE_G3D1,
		CMU_GATE_ASB_QE_G3D2,
		CMU_GATE_ASB_QE_G3D3,
		CMU_GATE_ASB_PPMU_G3D0,
		CMU_GATE_ASB_PPMU_G3D1,
		CMU_GATE_ASB_PPMU_G3D2,
		CMU_GATE_ASB_PPMU_G3D3,
		CMU_GATE_AXI2APB_G3D,
		CMU_GATE_BUSIF_HPMG3D,
		CMU_GATE_D_TZPC_G3D,
		CMU_GATE_GRAY2BIN_G3D,
		CMU_GATE_LHM_AXI_G3DSFR,
		CMU_GATE_LHM_AXI_P_G3D,
		CMU_GATE_LHS_AXI_G3DSFR,
		CMU_GATE_RSTNSYNC_G3D_BUSP,
		CMU_GATE_SYSREG_G3D,
		CMU_GATE_VGEN_LITE_G3D,
		CMU_GATE_XIU_P_G3D,
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(gates); i++) {
		u32 val = readl_relaxed(pd->cmu + gates[i]);

		if (on)
			val |= GATE_MANUAL | GATE_ENABLE;
		else
			val &= ~(GATE_MANUAL | GATE_ENABLE);
		writel_relaxed(val, pd->cmu + gates[i]);
	}
	/* Ensure gate writes complete before subsequent mux or PMU accesses. */
	wmb();
}

/*
 * Mirror the vendor pmucal G3D ON sequence: PLL_CON2 first, then the
 * CON0 mux-select bit.  PLL ratios (CON0/CON1 fields) are left as the
 * bootloader or ACPM configured them.
 */
static void exynos9820_g3d_pll_enable(struct exynos9820_g3d_pd *pd)
{
	u32 val;

	writel_relaxed(PLL_G3D_ON_CON2, pd->pll_top + PLL_CON2_PLL_G3D);
	val = readl_relaxed(pd->pll_top + PLL_CON0_PLL_G3D);
	val |= PLL_CON0_MUX_SEL;
	writel(val, pd->pll_top + PLL_CON0_PLL_G3D);
}

static void exynos9820_g3d_dump(struct exynos9820_g3d_pd *pd)
{
	dev_dbg(pd->dev, "cmu mux 0x100=%08x 0x120=%08x 0x140=%08x 0x1000=%08x\n",
		readl_relaxed(pd->cmu + CMU_MUX_EMBEDDED_G3D_USER),
		readl_relaxed(pd->cmu + CMU_MUX_G3D_BUS_USER),
		readl_relaxed(pd->cmu + CMU_MUX_G3D_SWITCH_USER),
		readl_relaxed(pd->cmu + CMU_MUX_CLK_G3D_BUSD));
	dev_dbg(pd->dev, "cmu gate 0x2000=%08x 0x2004=%08x div 0x1800=%08x 0x1804=%08x\n",
		readl_relaxed(pd->cmu + CMU_GATE_G3D_CMU_G3D_PCLK),
		readl_relaxed(pd->cmu + CMU_GATE_GPU_CLK),
		readl_relaxed(pd->cmu + CMU_DIV_CLK_G3D_BUSD),
		readl_relaxed(pd->cmu + CMU_DIV_CLK_G3D_BUSP));
	dev_dbg(pd->dev, "pll_g3d con0=%08x con1=%08x con2=%08x\n",
		readl_relaxed(pd->pll_top + PLL_CON0_PLL_G3D),
		readl_relaxed(pd->pll_top + PLL_CON1_PLL_G3D),
		readl_relaxed(pd->pll_top + PLL_CON2_PLL_G3D));
}

/*
 * Route the GPU core clock from the CMU_TOP G3D switch clock and open the
 * CMU_G3D leaf gates.  Must be called with the G3D power domain up and
 * DTZPC unlocked.
 */
static int exynos9820_g3d_cmu_setup(struct exynos9820_g3d_pd *pd)
{
	u32 val;
	int ret;

	/* Open the CMU_G3D gates first (CMU pclk included). */
	exynos9820_g3d_cmu_gates(pd, true);

	/* mout_cmu_g3d_switch_user: CLKCMU_G3D_SWITCH */
	val = readl_relaxed(pd->cmu + CMU_MUX_G3D_SWITCH_USER);
	val |= MUX_SEL;
	writel_relaxed(val, pd->cmu + CMU_MUX_G3D_SWITCH_USER);
	ret = readl_relaxed_poll_timeout(pd->cmu + CMU_MUX_G3D_SWITCH_USER,
					 val, !(val & MUX_USER_BUSY),
					 POLL_SLEEP_US, POLL_TIMEOUT_US);
	if (ret) {
		dev_err(pd->dev, "G3D switch mux timed out: %d\n", ret);
		return ret;
	}

	/* mout_clk_g3d_busd: MUX_CLKCMU_G3D_SWITCH_USER */
	val = readl_relaxed(pd->cmu + CMU_MUX_CLK_G3D_BUSD);
	val |= MUX_BUSD_SEL;
	writel_relaxed(val, pd->cmu + CMU_MUX_CLK_G3D_BUSD);
	ret = readl_relaxed_poll_timeout(pd->cmu + CMU_MUX_CLK_G3D_BUSD,
					 val, !(val & BUSY),
					 POLL_SLEEP_US, POLL_TIMEOUT_US);
	if (ret) {
		dev_err(pd->dev, "G3D bus mux timed out: %d\n", ret);
		return ret;
	}

	/*
	 * The G3D dividers (CLK_CON_DIV_DIV_CLK_G3D_BUSD/BUSP) are left at
	 * their hardware defaults: the vendor cmucal only SAVE_RESTOREs them
	 * and marks DIV_CLK_G3D_BUSD as EMPTY_CAL_ID (fixed ratio).
	 */

	/* mout_cmu_embedded_g3d_user: DIV_CLK_G3D_BUSD, enables GPU core clock */
	val = readl_relaxed(pd->cmu + CMU_MUX_EMBEDDED_G3D_USER);
	val |= MUX_SEL;
	writel_relaxed(val, pd->cmu + CMU_MUX_EMBEDDED_G3D_USER);
	ret = readl_relaxed_poll_timeout(pd->cmu + CMU_MUX_EMBEDDED_G3D_USER,
					 val, !(val & MUX_USER_BUSY),
					 POLL_SLEEP_US, POLL_TIMEOUT_US);
	if (ret) {
		dev_err(pd->dev, "embedded G3D mux timed out: %d\n", ret);
		return ret;
	}

	return 0;
}

static unsigned long exynos9820_g3d_dtzpc_unlock(void)
{
	struct arm_smccc_res res;

	arm_smccc_smc(SMC_CMD_PREPARE_PD_ONOFF, EXYNOS_WAKEUP_PD_DOWN,
		      EMBEDDED_G3D_TZPC_ADDR, RUNTIME_PM_TZPC_GROUP,
		      0, 0, 0, 0, &res);

	return res.a0;
}

static int exynos9820_g3d_pmu_wait_power(struct exynos9820_g3d_pd *pd,
					 u32 cfg_reg, u32 sts_reg, bool on)
{
	u32 target = on ? PMU_LOCAL_PWR_CFG : 0;
	u32 val;
	int ret;

	ret = regmap_update_bits(pd->pmu, cfg_reg, PMU_LOCAL_PWR_CFG, target);
	if (ret)
		return ret;

	return regmap_read_poll_timeout(pd->pmu, sts_reg, val,
					 (val & PMU_LOCAL_PWR_CFG) == target,
					 POLL_SLEEP_US, POLL_TIMEOUT_US);
}

/*
 * PMU-only power-off sequence.  Safe to call during power-on rollback before
 * DTZPC is unlocked or when CMU_G3D must not be touched.
 */
static int exynos9820_g3d_pmu_power_off(struct exynos9820_g3d_pd *pd)
{
	int ret;

	ret = exynos9820_g3d_pmu_wait_power(pd, PMU_EMBEDDED_G3D_CONFIGURATION,
					    PMU_EMBEDDED_G3D_STATUS, false);
	if (ret)
		return ret;
	usleep_range(130, 160);

	return exynos9820_g3d_pmu_wait_power(pd, PMU_G3D_CONFIGURATION,
					     PMU_G3D_STATUS, false);
}

static int exynos9820_g3d_pmu_power_on(struct exynos9820_g3d_pd *pd,
				       bool *was_off, bool allow_rollback)
{
	u32 outer_status, emb_status;
	bool outer_on, emb_on;
	int ret;

	ret = regmap_read(pd->pmu, PMU_G3D_STATUS, &outer_status);
	if (ret)
		return ret;
	ret = regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &emb_status);
	if (ret)
		return ret;

	outer_on = (outer_status & PMU_LOCAL_PWR_CFG) != 0;
	emb_on = (emb_status & PMU_LOCAL_PWR_CFG) != 0;
	*was_off = !outer_on || !emb_on;

	if (!outer_on) {
		/* Force the outer G3D domain into its off state first. */
		ret = exynos9820_g3d_pmu_wait_power(pd, PMU_G3D_CONFIGURATION,
						    PMU_G3D_STATUS, false);
		if (ret)
			return ret;
	}

	if (!outer_on || !emb_on) {
		ret = regmap_write(pd->pmu,
				   PMU_ATOMIC_SET(PMU_EMBEDDED_G3D_OUT),
				   PMU_EMBEDDED_G3D_OUT_EN);
		if (ret)
			return ret;
		usleep_range(250, 300);
	}

	/*
	 * Ensure outer CONFIGURATION matches ON even when already powered, in
	 * case an earlier aborted power-off cleared CONFIGURATION before
	 * timing out.
	 */
	ret = exynos9820_g3d_pmu_wait_power(pd, PMU_G3D_CONFIGURATION,
					    PMU_G3D_STATUS, true);
	if (ret) {
		if (!outer_on &&
		    regmap_update_bits(pd->pmu, PMU_G3D_CONFIGURATION,
				       PMU_LOCAL_PWR_CFG, 0))
			dev_err(pd->dev,
				"failed to cancel timed-out outer power-on\n");
		return ret;
	}
	if (!outer_on)
		usleep_range(250, 300);

	ret = exynos9820_g3d_pmu_wait_power(pd, PMU_EMBEDDED_G3D_CONFIGURATION,
					    PMU_EMBEDDED_G3D_STATUS, true);
	if (ret) {
		if (allow_rollback && *was_off &&
		    exynos9820_g3d_pmu_power_off(pd))
			dev_err(pd->dev,
				"failed to roll back G3D PMU power-on\n");
		return ret;
	}

	return 0;
}

static int exynos9820_g3d_power_on_hw(struct exynos9820_g3d_pd *pd,
				      bool allow_pmu_rollback)
{
	unsigned long smc_ret;
	bool was_off = false;
	int ret;

	/* Vendor order: PLL_G3D first, then the PMU sequence. */
	exynos9820_g3d_pll_enable(pd);

	ret = exynos9820_g3d_pmu_power_on(pd, &was_off, allow_pmu_rollback);
	if (ret)
		return ret;

	smc_ret = exynos9820_g3d_dtzpc_unlock();
	if (smc_ret) {
		dev_err(pd->dev,
			"DTZPC unlock SMC failed (0x%lx)%s\n", smc_ret,
			(allow_pmu_rollback && was_off) ?
			", rolling back PMU only" : "");
		ret = -EIO;
		goto rollback_pmu;
	}

	/*
	 * Unconditionally restore CMU_G3D gates and muxes even if the PMU
	 * reported the domain as already powered, so a failed power-off or
	 * out-of-sync genpd state can never leave the GPU unclocked.
	 */
	ret = exynos9820_g3d_cmu_setup(pd);
	if (ret)
		goto rollback_all;

	exynos9820_g3d_dump(pd);
	dev_dbg(pd->dev, "G3D domain powered on via G3D_SWITCH\n");

	return 0;

rollback_all:
	if (allow_pmu_rollback && was_off)
		exynos9820_g3d_cmu_gates(pd, false);
rollback_pmu:
	if (allow_pmu_rollback && was_off &&
	    exynos9820_g3d_pmu_power_off(pd))
		dev_err(pd->dev, "failed to roll back G3D PMU power-on\n");
	return ret;
}

static int exynos9820_g3d_pd_power_off(struct generic_pm_domain *genpd)
{
	struct exynos9820_g3d_pd *pd = container_of(genpd,
						    struct exynos9820_g3d_pd,
						    genpd);
	u32 qch, val;
	int ret, restore_ret;

	if (!allow_power_off)
		return -EBUSY;

	/*
	 * Vendor pre-power-off order: quiesce HPM QCH and close CMU_G3D leaf
	 * gates while the domain is still powered and DTZPC is unlocked, then
	 * run the PMU power-off handshake.  CMU_G3D (0x18400000) lives inside
	 * the G3D power domain and cannot be accessed once PMU drops power.
	 * On any PMU error, restore PMU/DTZPC/CMU_G3D/QCH so genpd never keeps
	 * the domain ON with gated GPU clocks.
	 */
	qch = readl_relaxed(pd->cmu + CMU_QCH_BUSIF_HPMG3D);
	val = qch & ~QCH_ENABLE;
	writel_relaxed(val, pd->cmu + CMU_QCH_BUSIF_HPMG3D);

	exynos9820_g3d_cmu_gates(pd, false);

	ret = exynos9820_g3d_pmu_power_off(pd);
	if (ret) {
		dev_err(pd->dev,
			"failed to power off G3D domain: %d, restoring clocks\n",
			ret);
		restore_ret = exynos9820_g3d_power_on_hw(pd, false);
		if (restore_ret)
			dev_err(pd->dev,
				"failed to restore G3D domain after power-off error: %d\n",
				restore_ret);
		else
			writel_relaxed(qch, pd->cmu + CMU_QCH_BUSIF_HPMG3D);
		return ret;
	}

	dev_dbg(pd->dev, "G3D domain powered off\n");
	return 0;
}

static int exynos9820_g3d_pd_power_on(struct generic_pm_domain *genpd)
{
	struct exynos9820_g3d_pd *pd = container_of(genpd,
						    struct exynos9820_g3d_pd,
						    genpd);

	return exynos9820_g3d_power_on_hw(pd, true);
}

static const char *exynos9820_g3d_get_domain_name(struct device *dev)
{
	const char *name;

	if (of_property_read_string(dev->of_node, "label", &name) < 0)
		name = dev_name(dev);

	return devm_kstrdup_const(dev, name, GFP_KERNEL);
}

static int exynos9820_g3d_pd_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct exynos9820_g3d_pd *pd;
	u32 outer_status, emb_status;
	bool is_on;
	int ret;

	pd = devm_kzalloc(dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	pd->dev = dev;
	pd->pmu = exynos_get_pmu_regmap_by_phandle(dev->of_node,
						   "samsung,pmu-syscon");
	if (IS_ERR(pd->pmu))
		return dev_err_probe(dev, PTR_ERR(pd->pmu),
				     "failed to get PMU regmap\n");

	pd->cmu = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(pd->cmu))
		return PTR_ERR(pd->cmu);

	pd->pll_top = devm_ioremap(dev, PLL_G3D_BASE, SZ_4K);
	if (!pd->pll_top)
		return -ENOMEM;

	pd->genpd.name = exynos9820_g3d_get_domain_name(dev);
	if (!pd->genpd.name)
		return -ENOMEM;

	pd->genpd.power_off = exynos9820_g3d_pd_power_off;
	pd->genpd.power_on = exynos9820_g3d_pd_power_on;

	/*
	 * Preserve the bootloader power state at probe rather than forcing a
	 * blind power cycle during early boot.  Keep the domain always-on by
	 * default because hardware power-off from active Panfrost/ACPM DVFS
	 * has been observed to time out; runtime power-off can be opted in via
	 * allow_power_off=1.
	 */
	ret = regmap_read(pd->pmu, PMU_G3D_STATUS, &outer_status);
	if (ret)
		return dev_err_probe(dev, ret,
				     "failed to read outer G3D PMU status\n");
	ret = regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &emb_status);
	if (ret)
		return dev_err_probe(dev, ret,
				     "failed to read embedded G3D PMU status\n");

	is_on = (outer_status & PMU_LOCAL_PWR_CFG) &&
		(emb_status & PMU_LOCAL_PWR_CFG);

	if (!allow_power_off) {
		if (!is_on) {
			ret = exynos9820_g3d_power_on_hw(pd, true);
			if (ret)
				return dev_err_probe(dev, ret,
						     "failed to power on G3D domain for always-on mode\n");
			is_on = true;
		}
		pd->genpd.flags |= GENPD_FLAG_ALWAYS_ON;
	}

	ret = pm_genpd_init(&pd->genpd, NULL, !is_on);
	if (ret)
		return ret;

	ret = of_genpd_add_provider_simple(dev->of_node, &pd->genpd);
	if (ret) {
		int cleanup_ret = pm_genpd_remove(&pd->genpd);

		if (cleanup_ret)
			dev_warn(dev, "failed to remove power domain: %d\n",
				 cleanup_ret);
		return ret;
	}

	platform_set_drvdata(pdev, pd);
	dev_info(dev, "registered %s power domain (boot state=%s, mode=%s, outer=0x%x embedded=0x%x)\n",
		 pd->genpd.name, is_on ? "on" : "off",
		 allow_power_off ? "runtime-pm" : "always-on",
		 outer_status, emb_status);

	return 0;
}

static void exynos9820_g3d_pd_remove(struct platform_device *pdev)
{
	struct exynos9820_g3d_pd *pd = platform_get_drvdata(pdev);
	int ret;

	of_genpd_del_provider(pdev->dev.of_node);
	ret = pm_genpd_remove(&pd->genpd);
	if (ret) {
		dev_warn(&pdev->dev, "failed to remove power domain: %d\n", ret);
		return;
	}

	if (!(pd->genpd.flags & GENPD_FLAG_ALWAYS_ON) &&
	    pd->genpd.status == GENPD_STATE_ON) {
		ret = exynos9820_g3d_pd_power_off(&pd->genpd);
		if (ret)
			dev_warn(&pdev->dev, "failed to power off domain: %d\n",
				 ret);
	}
}

static const struct of_device_id exynos9820_g3d_pd_of_match[] = {
	{ .compatible = "samsung,exynos9820-g3d-pd" },
	{ }
};
MODULE_DEVICE_TABLE(of, exynos9820_g3d_pd_of_match);

static struct platform_driver exynos9820_g3d_pd_driver = {
	.driver = {
		.name = "exynos9820-g3d-pd",
		.of_match_table = exynos9820_g3d_pd_of_match,
	},
	.probe = exynos9820_g3d_pd_probe,
	.remove = exynos9820_g3d_pd_remove,
};
module_platform_driver(exynos9820_g3d_pd_driver);

MODULE_AUTHOR("exynos-9825-mainline");
MODULE_DESCRIPTION("Samsung Exynos9820/9825 G3D power domain driver");
MODULE_LICENSE("GPL");
