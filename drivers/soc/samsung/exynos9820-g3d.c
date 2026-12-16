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
#include <linux/ktime.h>
#include <linux/mfd/syscon.h>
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
#define PMU_EMBEDDED_G3D_STATES			0x2108	/* unverified, read-only telemetry */
#define PMU_EMBEDDED_G3D_OUT			0x2120
#define PMU_EMBEDDED_G3D_IN			0x2124	/* unverified, read-only telemetry */
#define PMU_G3D_CONFIGURATION			0x2380
#define PMU_G3D_STATUS				0x2384
#define PMU_G3D_STATES				0x2388	/* unverified, read-only telemetry */
#define PMU_G3D_IN				0x23a4	/* unverified, read-only telemetry */

#define PMU_LOCAL_PWR_CFG			BIT(0)
#define PMU_EMBEDDED_G3D_OUT_EN			BIT(1)

/*
 * DTZPC unlock: after powering the domain, the secure monitor must open the
 * G3D block's TZPC so the non-secure world can program CMU_G3D.  Mirrors the
 * vendor exynos_pd_tz_restore() call (SMC_CMD_PREPARE_PD_ONOFF with the
 * need_smc value from the vendor pd-embedded_g3d DT node).
 */
#define SMC_CMD_PREPARE_PD_ONOFF		0x82000410
#define EXYNOS_GET_IN_PD_DOWN			0
#define EXYNOS_WAKEUP_PD_DOWN			1
#define RUNTIME_PM_TZPC_GROUP			2
#define EMBEDDED_G3D_TZPC_ADDR			0x18410204

/* CMU_G3D (0x18400000) register offsets */
#define CMU_MUX_EMBEDDED_G3D_USER		0x0100
#define CMU_MUX_EMBEDDED_G3D_USER_CON2		0x0108
#define CMU_MUX_G3D_BUS_USER			0x0120
#define CMU_MUX_G3D_BUS_USER_CON2		0x0128
#define CMU_MUX_G3D_SWITCH_USER			0x0140
#define CMU_MUX_G3D_SWITCH_USER_CON2		0x0148
#define CMU_G3D_CONTROLLER_OPTION		0x0800
#define CMU_EMBEDDED_G3D_CONTROLLER_OPTION	0x0804
#define CMU_G3D_SHORTSTOP			0x0820
#define CMU_G3D_CLKDIV2PH			0x0824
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
#define CMU_QCH_BASE				0x301c
#define CMU_QCH_BUSIF_HPMG3D			0x303c
#define CMU_QCH_END				0x306c
#define CMU_QCH_COUNT				(((CMU_QCH_END - CMU_QCH_BASE) / 4) + 1)

/* SYSREG_G3D (0x18420000) register offsets */
#define SYSREG_G3D_DRCG_EN			0x0104

#define GATE_MANUAL				BIT(20)
#define GATE_ENABLE				BIT(21)
#define GATE_ENABLE_HWACG			BIT(28)
#define MUX_SEL					BIT(4)
#define MUX_BUSD_SEL				BIT(0)
#define QCH_ENABLE				BIT(2)

/* CMU_G3D_CONTROLLER_OPTION (0x0800) bits matching clk-exynos-arm64.c */
#define OPT_EN_MEM_PWR_GATING			BIT(24)
#define OPT_EN_AUTO_GATING			BIT(28)
#define OPT_EN_PWR_MANAGEMENT			BIT(29)
#define OPT_EN_LAYER2_CTRL			BIT(30)
#define OPT_EN_DBG				BIT(31)
#define CMU_OPT_GLOBAL_EN_AUTO_GATING					\
	(OPT_EN_DBG | OPT_EN_LAYER2_CTRL | OPT_EN_PWR_MANAGEMENT |	\
	 OPT_EN_AUTO_GATING | OPT_EN_MEM_PWR_GATING)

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
#define PLL_CON0_LOCK_STAT			BIT(29)
#define PLL_CON0_ENABLE				BIT(31)

#define POLL_SLEEP_US				10
#define POLL_TIMEOUT_US				100000
#define PMU_PD_OFF_DELAY_US_MIN			130
#define PMU_PD_OFF_DELAY_US_MAX			160
#define G3D_MAX_OFF_RETRIES			2

struct exynos9820_g3d_gate {
	u32 off;
	bool infra;
};

static const struct exynos9820_g3d_gate exynos9820_g3d_gate_regs[] = {
	{ CMU_GATE_G3D_CMU_G3D_PCLK, true },
	{ CMU_GATE_GPU_CLK, false },
	{ CMU_GATE_HPM_G3D0, false },
	{ CMU_GATE_RSTNSYNC_G3D_OSCCLK, true },
	{ CMU_GATE_ASB_QE_G3D0, false },
	{ CMU_GATE_ASB_QE_G3D1, false },
	{ CMU_GATE_ASB_QE_G3D2, false },
	{ CMU_GATE_ASB_QE_G3D3, false },
	{ CMU_GATE_ASB_PPMU_G3D0, false },
	{ CMU_GATE_ASB_PPMU_G3D1, false },
	{ CMU_GATE_ASB_PPMU_G3D2, false },
	{ CMU_GATE_ASB_PPMU_G3D3, false },
	{ CMU_GATE_AXI2APB_G3D, true },
	{ CMU_GATE_BUSIF_HPMG3D, false },
	{ CMU_GATE_D_TZPC_G3D, false },
	{ CMU_GATE_GRAY2BIN_G3D, false },
	{ CMU_GATE_LHM_AXI_G3DSFR, true },
	{ CMU_GATE_LHM_AXI_P_G3D, true },
	{ CMU_GATE_LHS_AXI_G3DSFR, true },
	{ CMU_GATE_RSTNSYNC_G3D_BUSP, true },
	{ CMU_GATE_SYSREG_G3D, true },
	{ CMU_GATE_VGEN_LITE_G3D, false },
	{ CMU_GATE_XIU_P_G3D, true },
};

enum exynos9820_g3d_gate_mode {
	G3D_GATES_MANUAL_ON,
	G3D_GATES_OFF_HANDSHAKE,
};

struct exynos9820_g3d_cmu_save {
	bool valid;
	bool sysreg_valid;
	u32 option;
	u32 emb_option;
	u32 shortstop;
	u32 clkdiv2ph;
	u32 mux_emb;
	u32 mux_emb_con2;
	u32 mux_bus;
	u32 mux_bus_con2;
	u32 mux_switch;
	u32 mux_switch_con2;
	u32 mux_busd;
	u32 div_busd;
	u32 div_busp;
	u32 sysreg_drcg;
	u32 qch[CMU_QCH_COUNT];
	u32 gates[ARRAY_SIZE(exynos9820_g3d_gate_regs)];
};

struct exynos9820_g3d_pd {
	struct generic_pm_domain genpd;
	struct device *dev;
	struct regmap *pmu;
	struct regmap *sysreg;
	void __iomem *cmu;
	void __iomem *pll_top;
	struct exynos9820_g3d_cmu_save cmu_save;
	unsigned int off_failures;
	bool logged_first_off;
	bool logged_first_on;
	bool logged_post_wake_off;
	bool logged_pmu_off_entry;
	bool logged_pmu_post_wake_entry;
	bool logged_boot_cmu_save;
	bool logged_wake_cmu_save;
	bool off_failed;
};

static void exynos9820_g3d_cmu_set_gates(struct exynos9820_g3d_pd *pd,
					 enum exynos9820_g3d_gate_mode mode)
{
	unsigned int i;

	if (mode == G3D_GATES_MANUAL_ON) {
		for (i = 0; i < ARRAY_SIZE(exynos9820_g3d_gate_regs); i++) {
			u32 off = exynos9820_g3d_gate_regs[i].off;
			u32 val = readl_relaxed(pd->cmu + off);

			val |= GATE_MANUAL | GATE_ENABLE;
			val &= ~GATE_ENABLE_HWACG;
			writel_relaxed(val, pd->cmu + off);
		}
		/* Ensure gate writes complete before subsequent accesses. */
		wmb();
		return;
	}

	/*
	 * Close leaf/HPM/ASB/TZPC/GPU gates first while CMU_G3D_PCLK and
	 * AXI/APB bridges stay manually open, then hand the infrastructure
	 * gates to HWACG so the PMU CLKSTOP/LPI handshake can proceed without
	 * gating off CMU bus clocks prematurely.
	 */
	for (i = 0; i < ARRAY_SIZE(exynos9820_g3d_gate_regs); i++) {
		u32 off = exynos9820_g3d_gate_regs[i].off;
		u32 val;

		if (exynos9820_g3d_gate_regs[i].infra)
			continue;

		val = readl_relaxed(pd->cmu + off);
		val &= ~(GATE_MANUAL | GATE_ENABLE | GATE_ENABLE_HWACG);
		writel_relaxed(val, pd->cmu + off);
	}

	for (i = 0; i < ARRAY_SIZE(exynos9820_g3d_gate_regs); i++) {
		u32 off = exynos9820_g3d_gate_regs[i].off;
		u32 val;

		if (!exynos9820_g3d_gate_regs[i].infra)
			continue;

		val = readl_relaxed(pd->cmu + off);
		val &= ~GATE_MANUAL;
		val |= GATE_ENABLE | GATE_ENABLE_HWACG;
		writel_relaxed(val, pd->cmu + off);
	}
	/* Ensure gate writes complete before subsequent PMU accesses. */
	wmb();
}

static int exynos9820_g3d_mux_update(struct exynos9820_g3d_pd *pd, u32 off,
				     u32 mask, u32 set, u32 busy_mask,
				     const char *name)
{
	u32 val;
	int ret;

	val = readl_relaxed(pd->cmu + off);
	val = (val & ~mask) | (set & mask);
	writel_relaxed(val, pd->cmu + off);

	ret = readl_relaxed_poll_timeout(pd->cmu + off, val, !(val & busy_mask),
					 POLL_SLEEP_US, POLL_TIMEOUT_US);
	if (ret)
		dev_err_ratelimited(pd->dev, "%s mux (0x%03x=0x%08x) timed out: %d\n",
				    name, off, val, ret);

	return ret;
}

static int exynos9820_g3d_div_restore(struct exynos9820_g3d_pd *pd, u32 off,
				      u32 saved, const char *name)
{
	u32 val;
	int ret;

	writel_relaxed(saved, pd->cmu + off);
	ret = readl_relaxed_poll_timeout(pd->cmu + off, val, !(val & BUSY),
					 POLL_SLEEP_US, POLL_TIMEOUT_US);
	if (ret)
		dev_err_ratelimited(pd->dev, "%s div (0x%03x=0x%08x) timed out: %d\n",
				    name, off, val, ret);

	return ret;
}

static void exynos9820_g3d_log_cmu_save(struct exynos9820_g3d_pd *pd,
					const char *tag)
{
	const struct exynos9820_g3d_cmu_save *s = &pd->cmu_save;

	dev_info(pd->dev,
		 "cmu_save[%s]: opt=0x%x emb_opt=0x%x ss=0x%x div2ph=0x%x drcg=0x%x(v=%d) pll=0x%x/0x%x/0x%x\n",
		 tag, s->option, s->emb_option, s->shortstop, s->clkdiv2ph,
		 s->sysreg_drcg, s->sysreg_valid,
		 readl_relaxed(pd->pll_top + PLL_CON0_PLL_G3D),
		 readl_relaxed(pd->pll_top + PLL_CON1_PLL_G3D),
		 readl_relaxed(pd->pll_top + PLL_CON2_PLL_G3D));
	dev_info(pd->dev,
		 "cmu_save[%s]: mux[0x100=0x%x/%x 0x120=0x%x/%x 0x140=0x%x/%x 0x1000=0x%x] div[0x1800=0x%x 0x1804=0x%x]\n",
		 tag, s->mux_emb, s->mux_emb_con2, s->mux_bus, s->mux_bus_con2,
		 s->mux_switch, s->mux_switch_con2, s->mux_busd,
		 s->div_busd, s->div_busp);
	dev_info(pd->dev,
		 "cmu_save[%s]: qch[3c=0x%x 40=0x%x 44=0x%x 48=0x%x 4c=0x%x 50=0x%x 54=0x%x 68=0x%x 6c=0x%x]\n",
		 tag, s->qch[8], s->qch[9], s->qch[10], s->qch[11], s->qch[12],
		 s->qch[13], s->qch[14], s->qch[19], s->qch[20]);
}

static void exynos9820_g3d_cmu_save(struct exynos9820_g3d_pd *pd)
{
	struct exynos9820_g3d_cmu_save *s = &pd->cmu_save;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(exynos9820_g3d_gate_regs); i++)
		s->gates[i] = readl_relaxed(pd->cmu + exynos9820_g3d_gate_regs[i].off);

	/*
	 * Open all CMU_G3D gates (including CMU PCLK, SYSREG_G3D, and APB
	 * bridges) before reading controller/mux/div/QCH and SYSREG_G3D state.
	 */
	exynos9820_g3d_cmu_set_gates(pd, G3D_GATES_MANUAL_ON);

	s->option = readl_relaxed(pd->cmu + CMU_G3D_CONTROLLER_OPTION);
	s->emb_option = readl_relaxed(pd->cmu + CMU_EMBEDDED_G3D_CONTROLLER_OPTION);
	s->shortstop = readl_relaxed(pd->cmu + CMU_G3D_SHORTSTOP);
	s->clkdiv2ph = readl_relaxed(pd->cmu + CMU_G3D_CLKDIV2PH);
	s->mux_emb = readl_relaxed(pd->cmu + CMU_MUX_EMBEDDED_G3D_USER);
	s->mux_emb_con2 = readl_relaxed(pd->cmu + CMU_MUX_EMBEDDED_G3D_USER_CON2);
	s->mux_bus = readl_relaxed(pd->cmu + CMU_MUX_G3D_BUS_USER);
	s->mux_bus_con2 = readl_relaxed(pd->cmu + CMU_MUX_G3D_BUS_USER_CON2);
	s->mux_switch = readl_relaxed(pd->cmu + CMU_MUX_G3D_SWITCH_USER);
	s->mux_switch_con2 = readl_relaxed(pd->cmu + CMU_MUX_G3D_SWITCH_USER_CON2);
	s->mux_busd = readl_relaxed(pd->cmu + CMU_MUX_CLK_G3D_BUSD);
	s->div_busd = readl_relaxed(pd->cmu + CMU_DIV_CLK_G3D_BUSD);
	s->div_busp = readl_relaxed(pd->cmu + CMU_DIV_CLK_G3D_BUSP);

	for (i = 0; i < CMU_QCH_COUNT; i++)
		s->qch[i] = readl_relaxed(pd->cmu + CMU_QCH_BASE + (i * 4));

	if (pd->sysreg)
		s->sysreg_valid = !regmap_read(pd->sysreg, SYSREG_G3D_DRCG_EN,
					       &s->sysreg_drcg);

	s->valid = true;

	if (!pd->logged_boot_cmu_save) {
		pd->logged_boot_cmu_save = true;
		exynos9820_g3d_log_cmu_save(pd, "boot");
	} else if (pd->logged_first_on && !pd->logged_wake_cmu_save) {
		pd->logged_wake_cmu_save = true;
		exynos9820_g3d_log_cmu_save(pd, "post-wake");
	}
}

/*
 * Mirror the vendor pmucal G3D ON sequence: PLL_CON2 first, then ensure
 * PLL_G3D is enabled and locked before selecting the PLL output mux.
 * PLL ratios (CON0/CON1 fields) are left as the bootloader or ACPM
 * configured them.
 */
static int exynos9820_g3d_pll_enable(struct exynos9820_g3d_pd *pd)
{
	u32 val;
	int ret;

	writel_relaxed(PLL_G3D_ON_CON2, pd->pll_top + PLL_CON2_PLL_G3D);

	val = readl_relaxed(pd->pll_top + PLL_CON0_PLL_G3D);
	if (!(val & PLL_CON0_ENABLE) || !(val & PLL_CON0_LOCK_STAT)) {
		val = (val & ~PLL_CON0_MUX_SEL) | PLL_CON0_ENABLE;
		writel_relaxed(val, pd->pll_top + PLL_CON0_PLL_G3D);

		ret = readl_relaxed_poll_timeout(pd->pll_top + PLL_CON0_PLL_G3D,
						 val, val & PLL_CON0_LOCK_STAT,
						 POLL_SLEEP_US, POLL_TIMEOUT_US);
		if (ret) {
			dev_err(pd->dev,
				"PLL_G3D lock timed out (con0=0x%08x con2=0x%08x): %d\n",
				val, readl_relaxed(pd->pll_top + PLL_CON2_PLL_G3D),
				ret);
			return ret;
		}
	}

	val |= PLL_CON0_MUX_SEL;
	writel(val, pd->pll_top + PLL_CON0_PLL_G3D);

	return 0;
}

/*
 * Bypass and disable PLL_G3D after CMU_G3D muxes have parked on OSCCLK so an
 * active CMU_TOP PLL does not hold PMU clock-stop/off handshakes open.
 */
static void exynos9820_g3d_pll_disable(struct exynos9820_g3d_pd *pd)
{
	u32 val;

	val = readl_relaxed(pd->pll_top + PLL_CON0_PLL_G3D);
	if (val & PLL_CON0_MUX_SEL) {
		val &= ~PLL_CON0_MUX_SEL;
		writel(val, pd->pll_top + PLL_CON0_PLL_G3D);
		udelay(1);
	}
	if (val & PLL_CON0_ENABLE) {
		val &= ~PLL_CON0_ENABLE;
		writel(val, pd->pll_top + PLL_CON0_PLL_G3D);
	}
}

static void exynos9820_g3d_dump(struct exynos9820_g3d_pd *pd)
{
	u32 outer_cfg = 0, outer_st = 0, emb_cfg = 0, emb_st = 0, emb_out = 0;

	regmap_read(pd->pmu, PMU_G3D_CONFIGURATION, &outer_cfg);
	regmap_read(pd->pmu, PMU_G3D_STATUS, &outer_st);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_CONFIGURATION, &emb_cfg);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &emb_st);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_OUT, &emb_out);

	dev_dbg(pd->dev, "pmu outer cfg=%08x st=%08x emb cfg=%08x st=%08x out=%08x\n",
		outer_cfg, outer_st, emb_cfg, emb_st, emb_out);
	dev_dbg(pd->dev, "cmu mux 0x100=%08x 0x120=%08x 0x140=%08x 0x1000=%08x opt 0x800=%08x\n",
		readl_relaxed(pd->cmu + CMU_MUX_EMBEDDED_G3D_USER),
		readl_relaxed(pd->cmu + CMU_MUX_G3D_BUS_USER),
		readl_relaxed(pd->cmu + CMU_MUX_G3D_SWITCH_USER),
		readl_relaxed(pd->cmu + CMU_MUX_CLK_G3D_BUSD),
		readl_relaxed(pd->cmu + CMU_G3D_CONTROLLER_OPTION));
	dev_dbg(pd->dev, "cmu gate 0x2000=%08x 0x2004=%08x 0x2048=%08x qch 0x303c=%08x div 0x1800=%08x 0x1804=%08x\n",
		readl_relaxed(pd->cmu + CMU_GATE_G3D_CMU_G3D_PCLK),
		readl_relaxed(pd->cmu + CMU_GATE_GPU_CLK),
		readl_relaxed(pd->cmu + CMU_GATE_LHM_AXI_P_G3D),
		readl_relaxed(pd->cmu + CMU_QCH_BUSIF_HPMG3D),
		readl_relaxed(pd->cmu + CMU_DIV_CLK_G3D_BUSD),
		readl_relaxed(pd->cmu + CMU_DIV_CLK_G3D_BUSP));
	dev_dbg(pd->dev, "pll_g3d con0=%08x con1=%08x con2=%08x\n",
		readl_relaxed(pd->pll_top + PLL_CON0_PLL_G3D),
		readl_relaxed(pd->pll_top + PLL_CON1_PLL_G3D),
		readl_relaxed(pd->pll_top + PLL_CON2_PLL_G3D));
}

struct exynos9820_g3d_mux_step {
	u32 off;
	u32 mask;
	u32 val;
	u32 busy;
	const char *name;
};

static int exynos9820_g3d_apply_muxes(struct exynos9820_g3d_pd *pd,
				      const struct exynos9820_g3d_mux_step *steps,
				      size_t nr_steps, bool abort_on_err)
{
	size_t i;
	int ret, err = 0;

	for (i = 0; i < nr_steps; i++) {
		ret = exynos9820_g3d_mux_update(pd, steps[i].off, steps[i].mask,
						steps[i].val, steps[i].busy,
						steps[i].name);
		if (ret) {
			if (abort_on_err)
				return ret;
			err = ret;
		}
	}

	return err;
}

/*
 * Park CMU_G3D muxes on OSCCLK while gates are open, enable global HWACG,
 * and close the HPM QCH and leaf/HPM/ASB/TZPC gates before PMU power-off.
 */
static int exynos9820_g3d_cmu_park(struct exynos9820_g3d_pd *pd)
{
	static const struct exynos9820_g3d_mux_step park_muxes[] = {
		{ CMU_MUX_EMBEDDED_G3D_USER, MUX_SEL, 0, MUX_USER_BUSY,
		  "embedded G3D park" },
		{ CMU_MUX_G3D_BUS_USER, MUX_SEL, 0, MUX_USER_BUSY,
		  "G3D bus park" },
		{ CMU_MUX_G3D_SWITCH_USER, MUX_SEL, 0, MUX_USER_BUSY,
		  "G3D switch park" },
		{ CMU_MUX_CLK_G3D_BUSD, MUX_BUSD_SEL, 0, BUSY,
		  "G3D busd park" },
	};
	u32 opt, qch;
	int ret;

	exynos9820_g3d_cmu_set_gates(pd, G3D_GATES_MANUAL_ON);

	ret = exynos9820_g3d_apply_muxes(pd, park_muxes,
					 ARRAY_SIZE(park_muxes), true);
	if (ret)
		return ret;

	opt = readl_relaxed(pd->cmu + CMU_G3D_CONTROLLER_OPTION);
	opt |= CMU_OPT_GLOBAL_EN_AUTO_GATING;
	writel_relaxed(opt, pd->cmu + CMU_G3D_CONTROLLER_OPTION);

	opt = readl_relaxed(pd->cmu + CMU_EMBEDDED_G3D_CONTROLLER_OPTION);
	opt |= CMU_OPT_GLOBAL_EN_AUTO_GATING;
	writel_relaxed(opt, pd->cmu + CMU_EMBEDDED_G3D_CONTROLLER_OPTION);

	/*
	 * Read and close HPM QCH while all gates are still manually open so
	 * no register read occurs after any gate closes.
	 */
	qch = readl_relaxed(pd->cmu + CMU_QCH_BUSIF_HPMG3D);
	qch &= ~QCH_ENABLE;
	writel_relaxed(qch, pd->cmu + CMU_QCH_BUSIF_HPMG3D);

	exynos9820_g3d_cmu_set_gates(pd, G3D_GATES_OFF_HANDSHAKE);
	return 0;
}

static void exynos9820_g3d_cmu_restore_gates(struct exynos9820_g3d_pd *pd)
{
	const struct exynos9820_g3d_cmu_save *s = &pd->cmu_save;
	unsigned int i;

	if (!s->valid)
		return;

	for (i = 0; i < ARRAY_SIZE(exynos9820_g3d_gate_regs); i++) {
		u32 val = s->gates[i];

		if (val & GATE_MANUAL)
			val |= GATE_ENABLE;
		writel_relaxed(val, pd->cmu + exynos9820_g3d_gate_regs[i].off);
	}
	/* Ensure restored gate values take effect before subsequent accesses. */
	wmb();
}

/*
 * Restore the saved pre-power-off CMU_G3D state.  Used both on normal wake
 * (aborting on error so power-on rolls back) and on PMU power-off timeout
 * rollback (best-effort across all registers so the GPU stays active).
 */
static int exynos9820_g3d_cmu_restore_saved(struct exynos9820_g3d_pd *pd,
					    bool abort_on_err)
{
	const struct exynos9820_g3d_cmu_save *s = &pd->cmu_save;
	const struct exynos9820_g3d_mux_step muxes[] = {
		{ CMU_MUX_G3D_BUS_USER, (u32)~MUX_USER_BUSY, s->mux_bus,
		  MUX_USER_BUSY, "G3D bus restore" },
		{ CMU_MUX_G3D_SWITCH_USER, (u32)~MUX_USER_BUSY, s->mux_switch,
		  MUX_USER_BUSY, "G3D switch restore" },
		{ CMU_MUX_CLK_G3D_BUSD, (u32)~BUSY, s->mux_busd,
		  BUSY, "G3D busd mux restore" },
		{ CMU_MUX_EMBEDDED_G3D_USER, (u32)~MUX_USER_BUSY, s->mux_emb,
		  MUX_USER_BUSY, "embedded G3D restore" },
	};
	const struct {
		u32 off;
		u32 val;
		const char *name;
	} divs[] = {
		{ CMU_DIV_CLK_G3D_BUSD, s->div_busd, "G3D busd restore" },
		{ CMU_DIV_CLK_G3D_BUSP, s->div_busp, "G3D busp restore" },
	};
	unsigned int i;
	int ret, err = 0;

	if (!s->valid)
		return -EINVAL;

	exynos9820_g3d_cmu_set_gates(pd, G3D_GATES_MANUAL_ON);

	for (i = 0; i < ARRAY_SIZE(divs); i++) {
		ret = exynos9820_g3d_div_restore(pd, divs[i].off, divs[i].val,
						 divs[i].name);
		if (ret) {
			if (abort_on_err)
				return ret;
			err = ret;
		}
	}

	for (i = 0; i < CMU_QCH_COUNT; i++)
		writel_relaxed(s->qch[i], pd->cmu + CMU_QCH_BASE + (i * 4));

	writel_relaxed(s->mux_emb_con2, pd->cmu + CMU_MUX_EMBEDDED_G3D_USER_CON2);
	writel_relaxed(s->mux_bus_con2, pd->cmu + CMU_MUX_G3D_BUS_USER_CON2);
	writel_relaxed(s->mux_switch_con2, pd->cmu + CMU_MUX_G3D_SWITCH_USER_CON2);

	ret = exynos9820_g3d_apply_muxes(pd, muxes, ARRAY_SIZE(muxes),
					 abort_on_err);
	if (ret) {
		if (abort_on_err)
			return ret;
		err = ret;
	}

	/*
	 * Restore SYSREG_G3D DRCG_EN while CMU_GATE_SYSREG_G3D and APB bridge
	 * gates are manually open, before restoring controller options/HWACG.
	 */
	if (pd->sysreg && s->sysreg_valid) {
		ret = regmap_write(pd->sysreg, SYSREG_G3D_DRCG_EN,
				   s->sysreg_drcg);
		if (ret) {
			if (abort_on_err)
				return ret;
			err = ret;
		}
	}

	/*
	 * Restore embedded/outer controller auto-gating and power-management
	 * options, shortstop, and phase divider after mux switches complete.
	 */
	writel_relaxed(s->shortstop, pd->cmu + CMU_G3D_SHORTSTOP);
	writel_relaxed(s->clkdiv2ph, pd->cmu + CMU_G3D_CLKDIV2PH);
	writel_relaxed(s->emb_option, pd->cmu + CMU_EMBEDDED_G3D_CONTROLLER_OPTION);
	writel_relaxed(s->option, pd->cmu + CMU_G3D_CONTROLLER_OPTION);
	exynos9820_g3d_cmu_restore_gates(pd);
	return err;
}

/*
 * Restore saved CMU_G3D state after a power cycle, or fall back to routing
 * the GPU core clock from CMU_TOP G3D_SWITCH if no pre-off state was saved.
 * Must be called with the G3D power domain up and DTZPC unlocked.
 */
static int exynos9820_g3d_cmu_setup(struct exynos9820_g3d_pd *pd)
{
	static const struct exynos9820_g3d_mux_step fallback_muxes[] = {
		/* Keep PLL_G3D user mux parked on OSCCLK until ACPM reprograms it. */
		{ CMU_MUX_G3D_BUS_USER, MUX_SEL, 0, MUX_USER_BUSY, "G3D bus" },
		/* mout_cmu_g3d_switch_user: CLKCMU_G3D_SWITCH */
		{ CMU_MUX_G3D_SWITCH_USER, MUX_SEL, MUX_SEL, MUX_USER_BUSY,
		  "G3D switch" },
		/* mout_clk_g3d_busd: MUX_CLKCMU_G3D_SWITCH_USER */
		{ CMU_MUX_CLK_G3D_BUSD, MUX_BUSD_SEL, MUX_BUSD_SEL, BUSY,
		  "G3D busd" },
		/* mout_cmu_embedded_g3d_user: DIV_CLK_G3D_BUSD, enables GPU core clock */
		{ CMU_MUX_EMBEDDED_G3D_USER, MUX_SEL, MUX_SEL, MUX_USER_BUSY,
		  "embedded G3D" },
	};
	u32 opt;

	if (pd->cmu_save.valid)
		return exynos9820_g3d_cmu_restore_saved(pd, true);

	/* Open the CMU_G3D gates first (CMU pclk included). */
	exynos9820_g3d_cmu_set_gates(pd, G3D_GATES_MANUAL_ON);

	opt = readl_relaxed(pd->cmu + CMU_G3D_CONTROLLER_OPTION);
	opt |= CMU_OPT_GLOBAL_EN_AUTO_GATING;
	writel_relaxed(opt, pd->cmu + CMU_G3D_CONTROLLER_OPTION);

	opt = readl_relaxed(pd->cmu + CMU_EMBEDDED_G3D_CONTROLLER_OPTION);
	opt |= CMU_OPT_GLOBAL_EN_AUTO_GATING;
	writel_relaxed(opt, pd->cmu + CMU_EMBEDDED_G3D_CONTROLLER_OPTION);

	return exynos9820_g3d_apply_muxes(pd, fallback_muxes,
					  ARRAY_SIZE(fallback_muxes), true);
}

static unsigned long exynos9820_g3d_dtzpc_ctrl(bool unlock)
{
	struct arm_smccc_res res;

	arm_smccc_smc(SMC_CMD_PREPARE_PD_ONOFF,
		      unlock ? EXYNOS_WAKEUP_PD_DOWN : EXYNOS_GET_IN_PD_DOWN,
		      EMBEDDED_G3D_TZPC_ADDR, RUNTIME_PM_TZPC_GROUP,
		      0, 0, 0, 0, &res);

	return res.a0;
}

static unsigned long exynos9820_g3d_dtzpc_unlock(void)
{
	return exynos9820_g3d_dtzpc_ctrl(true);
}

static unsigned long exynos9820_g3d_dtzpc_save(void)
{
	return exynos9820_g3d_dtzpc_ctrl(false);
}

static int exynos9820_g3d_pmu_set_cfg(struct exynos9820_g3d_pd *pd,
				      u32 cfg_reg, u32 status_reg, bool on)
{
	u32 target = on ? PMU_LOCAL_PWR_CFG : 0;
	u32 val;
	int ret;

	ret = regmap_update_bits(pd->pmu, cfg_reg, PMU_LOCAL_PWR_CFG, target);
	if (ret)
		return ret;

	return regmap_read_poll_timeout(pd->pmu, status_reg, val,
					(val & PMU_LOCAL_PWR_CFG) == target,
					POLL_SLEEP_US, POLL_TIMEOUT_US);
}

struct exynos9820_g3d_pmu_snap {
	u32 outer_status;
	u32 outer_states;
	u32 outer_in;
	u32 emb_status;
	u32 emb_states;
	u32 emb_out;
	u32 emb_in;
};

static void exynos9820_g3d_pmu_read_snap(struct exynos9820_g3d_pd *pd,
					 struct exynos9820_g3d_pmu_snap *s)
{
	*s = (struct exynos9820_g3d_pmu_snap){ };
	regmap_read(pd->pmu, PMU_G3D_STATUS, &s->outer_status);
	regmap_read(pd->pmu, PMU_G3D_STATES, &s->outer_states);
	regmap_read(pd->pmu, PMU_G3D_IN, &s->outer_in);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &s->emb_status);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATES, &s->emb_states);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_OUT, &s->emb_out);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_IN, &s->emb_in);
}

static void exynos9820_g3d_pmu_log_telemetry(struct exynos9820_g3d_pd *pd,
					     bool warn, const char *phase,
					     const char *step, int ret,
					     s64 elapsed_us,
					     const struct exynos9820_g3d_pmu_snap *s)
{
	dev_printk(warn ? KERN_WARNING : KERN_INFO, pd->dev,
		   "%s %s %s (ret=%d retries=%u elapsed=%lldus): g3d[0x2384=0x%x 0x2388=0x%x 0x23a4=0x%x] emb[0x2104=0x%x 0x2108=0x%x 0x2120=0x%x 0x2124=0x%x]\n",
		   pd->genpd.name, phase, step, ret, pd->off_failures,
		   elapsed_us, s->outer_status, s->outer_states, s->outer_in,
		   s->emb_status, s->emb_states, s->emb_out, s->emb_in);
}

/*
 * PMU-only two-phase power-off sequence (embedded then outer with inter-phase
 * delay).  Safe to call during power-on rollback before DTZPC is unlocked or
 * when CMU_G3D must not be touched.  Sets *emb_off once embedded G3D status
 * clears.
 */
static int exynos9820_g3d_pmu_power_off(struct exynos9820_g3d_pd *pd,
					bool *emb_off)
{
	struct exynos9820_g3d_pmu_snap entry_snap = { };
	struct exynos9820_g3d_pmu_snap snap;
	bool post_wake = pd->logged_first_on && !pd->logged_pmu_post_wake_entry;
	bool capture_entry = !pd->logged_pmu_off_entry || post_wake;
	const char *fail_step;
	ktime_t start;
	int ret;

	if (emb_off)
		*emb_off = false;

	start = ktime_get();
	if (capture_entry)
		exynos9820_g3d_pmu_read_snap(pd, &entry_snap);

	ret = exynos9820_g3d_pmu_set_cfg(pd, PMU_EMBEDDED_G3D_CONFIGURATION,
					 PMU_EMBEDDED_G3D_STATUS, false);
	if (ret) {
		fail_step = "fail-emb";
		goto err_telemetry;
	}

	if (emb_off)
		*emb_off = true;
	usleep_range(PMU_PD_OFF_DELAY_US_MIN, PMU_PD_OFF_DELAY_US_MAX);

	ret = exynos9820_g3d_pmu_set_cfg(pd, PMU_G3D_CONFIGURATION,
					 PMU_G3D_STATUS, false);
	if (ret) {
		fail_step = "fail-outer";
		goto err_telemetry;
	}

	if (!pd->logged_pmu_off_entry) {
		pd->logged_pmu_off_entry = true;
		exynos9820_g3d_pmu_log_telemetry(pd, false, "pmu_off", "entry-ok",
						 0,
						 ktime_us_delta(ktime_get(), start),
						 &entry_snap);
	} else if (post_wake) {
		pd->logged_pmu_post_wake_entry = true;
		exynos9820_g3d_pmu_log_telemetry(pd, false, "pmu_off",
						 "post-wake-entry-ok", 0,
						 ktime_us_delta(ktime_get(), start),
						 &entry_snap);
	}

	return 0;

err_telemetry:
	if (post_wake) {
		pd->logged_pmu_post_wake_entry = true;
		exynos9820_g3d_pmu_log_telemetry(pd, true, "pmu_off",
						 "post-wake-entry", 0, 0,
						 &entry_snap);
	}
	exynos9820_g3d_pmu_read_snap(pd, &snap);
	exynos9820_g3d_pmu_log_telemetry(pd, true, "pmu_off", fail_step, ret,
					 ktime_us_delta(ktime_get(), start),
					 &snap);
	return ret;
}

static void exynos9820_g3d_power_off_rollback(struct exynos9820_g3d_pd *pd,
					      bool emb_off, int off_ret)
{
	u32 outer_status = 0, emb_status = 0, emb_out = 0;
	unsigned long smc_ret;
	int ret;

	regmap_read(pd->pmu, PMU_G3D_STATUS, &outer_status);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &emb_status);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_OUT, &emb_out);

	if (emb_off) {
		ret = regmap_update_bits(pd->pmu, PMU_EMBEDDED_G3D_OUT,
					 PMU_EMBEDDED_G3D_OUT_EN,
					 PMU_EMBEDDED_G3D_OUT_EN);
		if (ret) {
			dev_err_ratelimited(pd->dev,
					    "G3D power-off failed (%d, outer=0x%x emb=0x%x out=0x%x) and OUT restore failed: %d\n",
					    off_ret, outer_status, emb_status,
					    emb_out, ret);
			return;
		}
		usleep_range(250, 300);

		ret = exynos9820_g3d_pmu_set_cfg(pd, PMU_G3D_CONFIGURATION,
						 PMU_G3D_STATUS, true);
		if (ret) {
			dev_err_ratelimited(pd->dev,
					    "G3D power-off failed (%d, outer=0x%x emb=0x%x out=0x%x) and outer rollback failed: %d\n",
					    off_ret, outer_status, emb_status,
					    emb_out, ret);
			return;
		}

		usleep_range(250, 300);
		ret = exynos9820_g3d_pmu_set_cfg(pd,
						 PMU_EMBEDDED_G3D_CONFIGURATION,
						 PMU_EMBEDDED_G3D_STATUS, true);
		if (ret) {
			dev_err_ratelimited(pd->dev,
					    "G3D power-off failed (%d, outer=0x%x emb=0x%x out=0x%x) and embedded rollback failed: %d\n",
					    off_ret, outer_status, emb_status,
					    emb_out, ret);
			return;
		}

		smc_ret = exynos9820_g3d_dtzpc_unlock();
		if (smc_ret) {
			dev_err_ratelimited(pd->dev,
					    "G3D power-off failed (%d) and DTZPC unlock on rollback failed (0x%lx)\n",
					    off_ret, smc_ret);
			return;
		}
	} else {
		ret = exynos9820_g3d_pmu_set_cfg(pd,
						 PMU_EMBEDDED_G3D_CONFIGURATION,
						 PMU_EMBEDDED_G3D_STATUS, true);
		if (ret) {
			dev_err_ratelimited(pd->dev,
					    "G3D embedded power-off failed (%d, outer=0x%x emb=0x%x out=0x%x) and config restore failed: %d\n",
					    off_ret, outer_status, emb_status,
					    emb_out, ret);
			return;
		}

		smc_ret = exynos9820_g3d_dtzpc_unlock();
		if (smc_ret) {
			dev_err_ratelimited(pd->dev,
					    "G3D embedded power-off failed (%d) and DTZPC unlock on rollback failed (0x%lx)\n",
					    off_ret, smc_ret);
			return;
		}
	}

	ret = exynos9820_g3d_pll_enable(pd);
	if (ret)
		dev_err_ratelimited(pd->dev,
				    "failed to re-enable PLL_G3D on rollback: %d\n",
				    ret);

	exynos9820_g3d_cmu_restore_saved(pd, false);
	if (!pd->off_failed) {
		pd->off_failed = true;
		dev_err(pd->dev,
			"failed to power off %s domain (%d: outer=0x%x emb=0x%x out=0x%x); restored clocks so GPU stays active\n",
			pd->genpd.name, off_ret, outer_status, emb_status,
			emb_out);
	} else {
		dev_dbg(pd->dev,
			"failed to power off %s domain (%d: outer=0x%x emb=0x%x out=0x%x); restored clocks so GPU stays active\n",
			pd->genpd.name, off_ret, outer_status, emb_status,
			emb_out);
	}
}

static int exynos9820_g3d_power_off_hw(struct exynos9820_g3d_pd *pd,
				       bool save_cmu)
{
	u32 outer_status = 0, emb_status = 0, emb_out = 0;
	bool emb_off = false;
	int ret;

	if (save_cmu)
		exynos9820_g3d_cmu_save(pd);
	else
		exynos9820_g3d_cmu_set_gates(pd, G3D_GATES_MANUAL_ON);

	exynos9820_g3d_dump(pd);

	ret = exynos9820_g3d_cmu_park(pd);
	if (ret) {
		if (save_cmu)
			exynos9820_g3d_cmu_restore_saved(pd, false);
		return ret;
	}

	exynos9820_g3d_pll_disable(pd);

	{
		unsigned long smc_ret = exynos9820_g3d_dtzpc_save();

		if (smc_ret)
			dev_warn_once(pd->dev,
				      "DTZPC save SMC returned 0x%lx before G3D power-off\n",
				      smc_ret);
	}

	ret = exynos9820_g3d_pmu_power_off(pd, &emb_off);
	if (ret) {
		if (save_cmu)
			exynos9820_g3d_power_off_rollback(pd, emb_off, ret);
		return ret;
	}

	regmap_read(pd->pmu, PMU_G3D_STATUS, &outer_status);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &emb_status);
	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_OUT, &emb_out);
	if (save_cmu &&
	    (!pd->logged_first_off ||
	     (pd->logged_first_on && !pd->logged_post_wake_off) ||
	     pd->off_failed)) {
		pd->logged_first_off = true;
		if (pd->logged_first_on)
			pd->logged_post_wake_off = true;
		pd->off_failed = false;
		dev_info(pd->dev,
			 "%s domain powered off (outer=0x%x embedded=0x%x out=0x%x)\n",
			 pd->genpd.name, outer_status, emb_status, emb_out);
	} else {
		dev_dbg(pd->dev,
			"%s domain powered off (outer=0x%x embedded=0x%x out=0x%x)\n",
			pd->genpd.name, outer_status, emb_status, emb_out);
	}

	return 0;
}

static int exynos9820_g3d_pd_power_off(struct generic_pm_domain *genpd)
{
	struct exynos9820_g3d_pd *pd = container_of(genpd,
						    struct exynos9820_g3d_pd,
						    genpd);
	int ret;

	ret = exynos9820_g3d_power_off_hw(pd, true);
	if (ret) {
		pd->off_failures++;
		if (pd->off_failures >= G3D_MAX_OFF_RETRIES) {
			/*
			 * If hardware refuses power-off after bounded retries,
			 * mark genpd always-on while keeping GENPD_STATE_ON so
			 * genpd state stays truthful without silent -EAGAIN or
			 * repeated poll timeouts.
			 */
			pd->genpd.flags |= GENPD_FLAG_ALWAYS_ON;
			dev_warn(pd->dev,
				 "%s power-off failed %u times (%d); pinning domain always-on so GPU stays active\n",
				 pd->genpd.name, pd->off_failures, ret);
		}
		return ret;
	}

	pd->off_failures = 0;
	return 0;
}

static int exynos9820_g3d_pd_power_on(struct generic_pm_domain *genpd)
{
	struct exynos9820_g3d_pd *pd = container_of(genpd,
						    struct exynos9820_g3d_pd,
						    genpd);
	u32 outer_status = 0, emb_status = 0, emb_out = 0;
	const char *clk_src;
	unsigned long smc_ret;
	int ret;

	/* Vendor order: PLL_G3D first, then the PMU sequence. */
	ret = exynos9820_g3d_pll_enable(pd);
	if (ret)
		return ret;

	/* Ensure both domains start from off without stalling outer on inner. */
	ret = regmap_read(pd->pmu, PMU_EMBEDDED_G3D_STATUS, &emb_status);
	if (ret)
		goto err_pll;
	if (emb_status & PMU_LOCAL_PWR_CFG) {
		ret = exynos9820_g3d_pmu_power_off(pd, NULL);
		if (ret)
			goto err_pll;
	} else {
		ret = regmap_read(pd->pmu, PMU_G3D_STATUS, &outer_status);
		if (ret)
			goto err_pll;
		if (outer_status & PMU_LOCAL_PWR_CFG) {
			ret = exynos9820_g3d_pmu_set_cfg(pd,
							 PMU_G3D_CONFIGURATION,
							 PMU_G3D_STATUS, false);
			if (ret)
				goto err_pll;
		}
	}

	/*
	 * Request power for the outer G3D domain, then the embedded Mali core.
	 * Use direct regmap_update_bits on PMU_EMBEDDED_G3D_OUT under the PMU
	 * raw spinlock so BIT(1) is updated cleanly without atomic bit-index
	 * ambiguity.
	 */
	ret = regmap_update_bits(pd->pmu, PMU_EMBEDDED_G3D_OUT,
				 PMU_EMBEDDED_G3D_OUT_EN,
				 PMU_EMBEDDED_G3D_OUT_EN);
	if (ret)
		goto err_pll;
	usleep_range(250, 300);

	ret = exynos9820_g3d_pmu_set_cfg(pd, PMU_G3D_CONFIGURATION,
					 PMU_G3D_STATUS, true);
	if (ret) {
		if (exynos9820_g3d_pmu_set_cfg(pd, PMU_G3D_CONFIGURATION,
					       PMU_G3D_STATUS, false))
			dev_err(pd->dev,
				"failed to cancel timed-out outer power-on\n");
		regmap_update_bits(pd->pmu, PMU_EMBEDDED_G3D_OUT,
				   PMU_EMBEDDED_G3D_OUT_EN, 0);
		goto err_pll;
	}
	usleep_range(250, 300);

	ret = exynos9820_g3d_pmu_set_cfg(pd, PMU_EMBEDDED_G3D_CONFIGURATION,
					 PMU_EMBEDDED_G3D_STATUS, true);
	if (ret)
		goto rollback_pmu;

	smc_ret = exynos9820_g3d_dtzpc_unlock();
	if (smc_ret) {
		dev_err(pd->dev,
			"DTZPC unlock SMC failed (0x%lx), rolling back PMU only\n",
			smc_ret);
		ret = -EIO;
		goto rollback_pmu;
	}

	ret = exynos9820_g3d_cmu_setup(pd);
	if (ret)
		goto rollback_all;

	exynos9820_g3d_dump(pd);
	clk_src = pd->cmu_save.valid ? "saved CMU" : "G3D_SWITCH";
	if (!pd->logged_first_on) {
		struct exynos9820_g3d_pmu_snap snap;

		pd->logged_first_on = true;
		exynos9820_g3d_pmu_read_snap(pd, &snap);
		outer_status = snap.outer_status;
		emb_status = snap.emb_status;
		emb_out = snap.emb_out;
		dev_info(pd->dev,
			 "%s domain powered on via %s (outer=0x%x embedded=0x%x out=0x%x)\n",
			 pd->genpd.name, clk_src, outer_status, emb_status,
			 emb_out);
		exynos9820_g3d_pmu_log_telemetry(pd, false, "pmu_on", "first-wake",
						 0, 0, &snap);
	} else {
		dev_dbg(pd->dev, "%s domain powered on via %s\n",
			pd->genpd.name, clk_src);
	}

	pd->off_failures = 0;

	return 0;

rollback_all:
	if (exynos9820_g3d_power_off_hw(pd, false))
		dev_err(pd->dev, "failed to roll back G3D CMU/PMU power-on\n");
	return ret;

rollback_pmu:
	if (exynos9820_g3d_pmu_power_off(pd, NULL))
		dev_err(pd->dev, "failed to roll back G3D PMU power-on\n");
err_pll:
	exynos9820_g3d_pll_disable(pd);
	return ret;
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
	u32 outer_status, emb_status, emb_out = 0;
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

	pd->sysreg = syscon_regmap_lookup_by_compatible("samsung,exynos9820-g3d-sysreg");
	if (IS_ERR(pd->sysreg)) {
		dev_warn(dev, "SYSREG_G3D syscon unavailable (%pe); DRCG state will not be restored\n",
			 pd->sysreg);
		pd->sysreg = NULL;
	}

	pd->genpd.name = exynos9820_g3d_get_domain_name(dev);
	if (!pd->genpd.name)
		return -ENOMEM;

	pd->genpd.power_off = exynos9820_g3d_pd_power_off;
	pd->genpd.power_on = exynos9820_g3d_pd_power_on;

	/*
	 * Preserve the bootloader power state at probe rather than forcing a
	 * blind power cycle during early boot; genpd will switch the domain
	 * off once unused or when panfrost enters runtime PM suspend.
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

	regmap_read(pd->pmu, PMU_EMBEDDED_G3D_OUT, &emb_out);
	platform_set_drvdata(pdev, pd);
	dev_info(dev, "registered %s power domain (boot state=%s, outer=0x%x embedded=0x%x out=0x%x)\n",
		 pd->genpd.name, is_on ? "on" : "off",
		 outer_status, emb_status, emb_out);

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

	if (pd->genpd.status == GENPD_STATE_ON &&
	    !(pd->genpd.flags & GENPD_FLAG_ALWAYS_ON)) {
		ret = exynos9820_g3d_power_off_hw(pd, true);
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
