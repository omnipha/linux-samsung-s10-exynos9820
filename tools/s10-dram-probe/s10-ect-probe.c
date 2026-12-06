// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only ECT (Exynos Characteristic Table) parser probe for Exynos 9820.
 * Dumps DVFS and MINLOCK tables from reserved memory 0x95000000 to dmesg.
 */

#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/string.h>

#define ECT_PHYS_BASE	0x95000000UL
#define ECT_SIZE	0x3a000UL

static const u8 *ect_read_u32(const u8 *p, const u8 *end, u32 *val)
{
	if (!p || p + 4 > end)
		return NULL;
	*val = le32_to_cpup((const __le32 *)p);
	return p + 4;
}

static const u8 *ect_read_str(const u8 *p, const u8 *end, const char **out)
{
	u32 len, padded;

	p = ect_read_u32(p, end, &len);
	if (!p || len > 256)
		return NULL;
	padded = ALIGN(len + 1, 4);
	if (p + padded > end)
		return NULL;
	*out = (const char *)p;
	return p + padded;
}

static void dump_minlock(const u8 *blk, const u8 *end)
{
	const u8 *p = blk;
	u32 pver, ver, ndom, i;

	p = ect_read_u32(p, end, &pver);
	p = ect_read_u32(p, end, &ver);
	p = ect_read_u32(p, end, &ndom);
	if (!p || ndom > 64) {
		pr_err("s10-ect-probe: invalid MINLOCK header\n");
		return;
	}
	pr_info("s10-ect-probe: MINLOCK pver=%u ver=0x%08x ndom=%u\n",
		pver, ver, ndom);

	for (i = 0; i < ndom; i++) {
		const char *dname = NULL;
		u32 off = 0, nlev = 0, j;
		const u8 *dp;

		p = ect_read_str(p, end, &dname);
		p = ect_read_u32(p, end, &off);
		if (!p)
			break;
		dp = blk + off;
		dp = ect_read_u32(dp, end, &nlev);
		if (!dp || nlev > 128) {
			pr_warn("s10-ect-probe: MINLOCK[%s] bad nlev=%u\n",
				dname, nlev);
			continue;
		}
		pr_info("s10-ect-probe: MINLOCK[%s] levels=%u\n", dname, nlev);
		for (j = 0; j < nlev; j++) {
			u32 main_f = 0, sub_f = 0;

			dp = ect_read_u32(dp, end, &main_f);
			dp = ect_read_u32(dp, end, &sub_f);
			if (!dp)
				break;
			pr_info("s10-ect-probe:   %s: main=%u sub=%u\n",
				dname, main_f, sub_f);
		}
	}
}

static void dump_dvfs(const u8 *blk, const u8 *end)
{
	const u8 *p = blk;
	u32 pver, ver, ndom, i;

	p = ect_read_u32(p, end, &pver);
	p = ect_read_u32(p, end, &ver);
	p = ect_read_u32(p, end, &ndom);
	if (!p || ndom > 64) {
		pr_err("s10-ect-probe: invalid DVFS header\n");
		return;
	}
	pr_info("s10-ect-probe: DVFS pver=%u ver=0x%08x ndom=%u\n",
		pver, ver, ndom);

	for (i = 0; i < ndom; i++) {
		const char *dname = NULL;
		u32 off = 0, maxf = 0, minf = 0, boot_idx = 0, res_idx = 0;
		u32 mode = 1, nclk = 0, nlev = 0, j;
		const u8 *dp;

		p = ect_read_str(p, end, &dname);
		p = ect_read_u32(p, end, &off);
		if (!p)
			break;

		dp = blk + off;
		dp = ect_read_u32(dp, end, &maxf);
		dp = ect_read_u32(dp, end, &minf);
		if (pver >= 2) {
			dp = ect_read_u32(dp, end, &boot_idx);
			dp = ect_read_u32(dp, end, &res_idx);
		}
		if (pver >= 3)
			dp = ect_read_u32(dp, end, &mode);
		dp = ect_read_u32(dp, end, &nclk);
		dp = ect_read_u32(dp, end, &nlev);
		if (!dp || nclk > 64 || nlev > 128)
			continue;

		if (mode == 2) {
			dp += nclk * 4;
		} else {
			for (j = 0; j < nclk; j++) {
				const char *cname = NULL;

				dp = ect_read_str(dp, end, &cname);
			}
		}

		pr_info("s10-ect-probe: DVFS[%s] min=%u max=%u boot_idx=%u nlev=%u\n",
			dname, minf, maxf, boot_idx, nlev);
		for (j = 0; j < nlev; j++) {
			u32 freq = 0, en = 0;

			dp = ect_read_u32(dp, end, &freq);
			dp = ect_read_u32(dp, end, &en);
			if (!dp)
				break;
			if (!strcmp(dname, "dvfs_mif") ||
			    !strcmp(dname, "dvfs_int") ||
			    !strcmp(dname, "dvfs_cpucl0") ||
			    !strcmp(dname, "dvfs_cpucl1") ||
			    !strcmp(dname, "dvfs_cpucl2") ||
			    !strcmp(dname, "dvfs_g3d"))
				pr_info("s10-ect-probe:   %s[%u]: freq=%u en=%d\n",
					dname, j, freq, (s32)en);
		}
	}
}

static int __init s10_ect_probe_init(void)
{
	const u8 *base, *end, *p;
	u32 total_size = 0, nhdr = 0, i;

	base = memremap(ECT_PHYS_BASE, ECT_SIZE, MEMREMAP_WB);
	if (!base) {
		pr_err("s10-ect-probe: memremap 0x%lx failed\n", ECT_PHYS_BASE);
		return -ENOMEM;
	}
	end = base + ECT_SIZE;

	if (memcmp(base, "PARA", 4) != 0) {
		pr_err("s10-ect-probe: bad signature %4ph\n", base);
		memunmap((void *)base);
		return -EINVAL;
	}

	p = base + 8;
	p = ect_read_u32(p, end, &total_size);
	p = ect_read_u32(p, end, &nhdr);
	pr_info("s10-ect-probe: PARA ver=%.4s total_size=%u nhdr=%u\n",
		base + 4, total_size, nhdr);

	for (i = 0; p && i < nhdr && i < 64; i++) {
		const char *bname = NULL;
		u32 off = 0;

		p = ect_read_str(p, end, &bname);
		p = ect_read_u32(p, end, &off);
		if (!p || off >= ECT_SIZE)
			break;
		pr_info("s10-ect-probe: block[%u]=%s off=0x%x\n", i, bname, off);
		if (!strcmp(bname, "MINLOCK"))
			dump_minlock(base + off, end);
		else if (!strcmp(bname, "DVFS"))
			dump_dvfs(base + off, end);
	}

	memunmap((void *)base);
	return 0;
}

static void __exit s10_ect_probe_exit(void)
{
}

module_init(s10_ect_probe_init);
module_exit(s10_ect_probe_exit);

MODULE_DESCRIPTION("Read-only Exynos 9820 ECT probe");
MODULE_LICENSE("GPL");
