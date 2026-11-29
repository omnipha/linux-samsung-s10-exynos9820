// SPDX-License-Identifier: GPL-2.0
/*
 * Samsung Galaxy S10 (Exynos 9820) NFC Clock-Out Helper Module.
 *
 * Configures the SoC CLKOUT1 pad (stock "OSC_NFC") that feeds the NFC chip XI clock.
 *
 * Exynos 9820 PMU register map at offset 0xa0c (CLKOUT1):
 * - Bit 0: CLKOUT_DISABLE (CLK_GATE_SET_TO_DISABLE flag semantics).
 *          0 = clock output enabled (un-gated).
 *          1 = clock output disabled (gated, reset default 0x1).
 * - Bits [13:8]: MUX selector (0x3f mask).
 *          0 = oscclk (26 MHz main oscillator / TCXO).
 *
 * Writing 0x0 to PMU 0xa0c enables the 26 MHz clock output (ON).
 */
#include <linux/module.h>
#include <linux/mfd/syscon.h>
#include <linux/regmap.h>

static unsigned int offset = 0xa0c;
static unsigned int sel;
static bool disable;
module_param(offset, uint, 0644);
module_param(sel, uint, 0644);
module_param(disable, bool, 0644);

static int __init s10_nfc_clkout_init(void)
{
	struct regmap *rm = syscon_regmap_lookup_by_compatible("samsung,exynos9820-pmu");
	unsigned int old = 0, now = 0, val;

	if (IS_ERR(rm))
		return PTR_ERR(rm);
	regmap_read(rm, offset, &old);
	val = (old & ~(0x3fu << 8) & ~1u) | (sel << 8) | (disable ? 1 : 0);
	regmap_write(rm, offset, val);
	regmap_read(rm, offset, &now);
	pr_info("s10-nfc-clkout: PMU[0x%x] 0x%x -> 0x%x (now 0x%x)\n", offset, old, val, now);
	return 0;
}
module_init(s10_nfc_clkout_init);

static void __exit s10_nfc_clkout_exit(void)
{
	struct regmap *rm = syscon_regmap_lookup_by_compatible("samsung,exynos9820-pmu");
	unsigned int old = 0, now = 0, val;

	if (IS_ERR(rm))
		return;
	regmap_read(rm, offset, &old);
	/* On module unload, set bit 0 (disable) to gate clock output back to reset state */
	val = old | 1u;
	regmap_write(rm, offset, val);
	regmap_read(rm, offset, &now);
	pr_info("s10-nfc-clkout: exit PMU[0x%x] 0x%x -> 0x%x (now 0x%x)\n", offset, old, val, now);
}
module_exit(s10_nfc_clkout_exit);

MODULE_DESCRIPTION("S10 NFC CLKOUT1 enable/disable helper");
MODULE_LICENSE("GPL");
