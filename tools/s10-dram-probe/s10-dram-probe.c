// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only DRAM size and memory-controller diagnostic probe for Exynos 9820.
 * Intended only for temporary diagnostic verification (issue #239).
 */

#include <linux/arm-smccc.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/printk.h>

static bool read_chipid = true;
module_param(read_chipid, bool, 0444);
MODULE_PARM_DESC(read_chipid, "Read ChipID PRO_ID and REV at 0x10000000");

static bool read_acpm_ddr = true;
module_param(read_acpm_ddr, bool, 0444);
MODULE_PARM_DESC(read_acpm_ddr, "Read LPDDR4 info in ACPM SRAM at 0x02062c00");

static bool read_bl2_size;
module_param(read_bl2_size, bool, 0444);
MODULE_PARM_DESC(read_bl2_size, "Read 64-bit DRAM byte count at 0x02038848");

static bool read_dmc;
module_param(read_dmc, bool, 0444);
MODULE_PARM_DESC(read_dmc, "Read DREX0..3 registers at 0x1b[c-f]30000");

static bool query_smc;
module_param(query_smc, bool, 0444);
MODULE_PARM_DESC(query_smc, "Query EL3 protected DRAM hole SMCs");

static void probe_chipid(void)
{
	void __iomem *base = ioremap(0x10000000, 0x100);

	if (!base) {
		pr_err("s10-dram-probe: ioremap chipid failed\n");
		return;
	}
	/* Read only PRO_ID (0x00) and REV (0x10); avoid unique/lot ID regs. */
	pr_info("s10-dram-probe: CHIPID PRO_ID=0x%08x REV=0x%08x\n",
		readl(base + 0x00), readl(base + 0x10));
	iounmap(base);
}

static void probe_acpm_ddr(void)
{
	void __iomem *base = ioremap(0x02062000, 0x1000);
	u32 v0, v1, v2, v3;

	if (!base) {
		pr_err("s10-dram-probe: ioremap 0x02062000 failed\n");
		return;
	}
	v0 = readl(base + 0xc00);
	v1 = readl(base + 0xc04);
	v2 = readl(base + 0xc08);
	v3 = readl(base + 0xc0c);
	pr_info("s10-dram-probe: 0x02062c00..c0c = %08x %08x %08x %08x (mfg=0x%02x proc=0x%02x)\n",
		v0, v1, v2, v3, (v0 >> 8) & 0xff, (v1 >> 8) & 0xff);
	iounmap(base);
}

static void probe_bl2_size(void)
{
	void __iomem *base = ioremap(0x02038000, 0x1000);
	u64 dram_bytes;

	if (!base) {
		pr_err("s10-dram-probe: ioremap 0x02038000 failed\n");
		return;
	}
	dram_bytes = readq(base + 0x848);
	pr_info("s10-dram-probe: 0x02038848 dram_bytes=0x%llx (%llu MiB, %llu GiB)\n",
		dram_bytes, dram_bytes >> 20, dram_bytes >> 30);
	iounmap(base);
}

static void probe_dmc(void)
{
	static const phys_addr_t drex_bases[] = {
		0x1bc30000, 0x1bd30000, 0x1be30000, 0x1bf30000
	};
	int i;

	for (i = 0; i < ARRAY_SIZE(drex_bases); i++) {
		void __iomem *base = ioremap(drex_bases[i], 0x100);

		if (!base) {
			pr_err("s10-dram-probe: ioremap 0x%pa failed\n",
			       &drex_bases[i]);
			continue;
		}
		pr_info("s10-dram-probe: DREX%d @0x%pa: +0x00=%08x +0x04=%08x +0x08=%08x +0x0c=%08x +0x10=%08x +0x4c=%08x\n",
			i, &drex_bases[i],
			readl(base + 0x00), readl(base + 0x04),
			readl(base + 0x08), readl(base + 0x0c),
			readl(base + 0x10), readl(base + 0x4c));
		iounmap(base);
	}
}

static void probe_smc(void)
{
	struct arm_smccc_res res;

	arm_smccc_smc(0xfffffffffffffed2ULL, 2, 0, 0, 0, 0, 0, 0, &res);
	pr_info("s10-dram-probe: SMC(-302, 2) = 0x%lx 0x%lx 0x%lx 0x%lx\n",
		res.a0, res.a1, res.a2, res.a3);

	arm_smccc_smc(0xffffffff82002060ULL, 1, 0, 0, 0, 0, 0, 0, &res);
	pr_info("s10-dram-probe: SMC(0x82002060, 1) = 0x%lx 0x%lx 0x%lx 0x%lx\n",
		res.a0, res.a1, res.a2, res.a3);
}

static int __init s10_dram_probe_init(void)
{
	if (read_chipid)
		probe_chipid();
	if (read_acpm_ddr)
		probe_acpm_ddr();
	if (read_bl2_size)
		probe_bl2_size();
	if (read_dmc)
		probe_dmc();
	if (query_smc)
		probe_smc();
	return 0;
}

static void __exit s10_dram_probe_exit(void)
{
}

module_init(s10_dram_probe_init);
module_exit(s10_dram_probe_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Exynos 9820 read-only DRAM probe");
