/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Shared Secure-World SMC definitions and early-boot TRNG helpers for Exynos
 * SoCs using the Samsung SiP SMC_CMD_RANDOM (0x82001012) interface.
 */
#ifndef _SOC_SAMSUNG_EXYNOS_TRNG_SMC_H
#define _SOC_SAMSUNG_EXYNOS_TRNG_SMC_H

#include <linux/arm-smccc.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/types.h>

#define EXYNOS_SMC_CALL_VAL(func_num)			\
	ARM_SMCCC_CALL_VAL(ARM_SMCCC_FAST_CALL,		\
			   ARM_SMCCC_SMC_32,		\
			   ARM_SMCCC_OWNER_SIP,		\
			   func_num)

/* SMC command for DTRNG access */
#define EXYNOS_SMC_CMD_RANDOM		EXYNOS_SMC_CALL_VAL(0x1012)

/* EXYNOS_SMC_CMD_RANDOM: arguments */
#define EXYNOS_HWRNG_INIT		0x0
#define EXYNOS_HWRNG_EXIT		0x1
#define EXYNOS_HWRNG_GET_DATA		0x2
#define EXYNOS_HWRNG_RESUME		0x3

/* EXYNOS_SMC_CMD_RANDOM: return values */
#define EXYNOS_HWRNG_RET_OK		0x0
#define EXYNOS_HWRNG_RET_RETRY_ERROR	0x2

#define EXYNOS_HWRNG_MAX_TRIES		100

#if defined(CONFIG_ARM64) && defined(CONFIG_ARCH_EXYNOS)
#include <asm/vdso/processor.h>

/**
 * exynos_trng_smc_read_early() - Read random bytes via Exynos TRNG SMC.
 * @out: destination buffer
 * @size: number of bytes to read
 *
 * Uses inline SMCCC v1.1 SMC calls and stack-local state so it can run safely
 * in both the EFI stub and arm64 PI early-boot contexts without globals or
 * absolute relocations.
 *
 * Return: 0 on success (with @size bytes written), or -EIO on failure.
 */
static inline int exynos_trng_smc_read_early(void *out, size_t size)
{
	struct arm_smccc_res res;
	u8 *dst = out;
	size_t copied = 0;
	int tries = 0;
	u8 nonzero = 0;
	size_t i;

	if (!size)
		return 0;

	arm_smccc_1_1_smc(EXYNOS_SMC_CMD_RANDOM, EXYNOS_HWRNG_INIT,
			  0, 0, 0, 0, 0, 0, &res);
	if (res.a0 != EXYNOS_HWRNG_RET_OK)
		return -EIO;

	while (copied < size) {
		u32 words[2];
		size_t chunk;

		arm_smccc_1_1_smc(EXYNOS_SMC_CMD_RANDOM, EXYNOS_HWRNG_GET_DATA,
				  0, 0, 0, 0, 0, 0, &res);
		if (res.a0 == EXYNOS_HWRNG_RET_OK) {
			words[0] = (u32)res.a2;
			words[1] = (u32)res.a3;
			chunk = size - copied;
			if (chunk > sizeof(words))
				chunk = sizeof(words);
			memcpy(dst + copied, words, chunk);
			copied += chunk;
			tries = 0;
		} else if (res.a0 == EXYNOS_HWRNG_RET_RETRY_ERROR) {
			if (++tries >= EXYNOS_HWRNG_MAX_TRIES)
				break;
			cpu_relax();
		} else {
			break;
		}
	}

	arm_smccc_1_1_smc(EXYNOS_SMC_CMD_RANDOM, EXYNOS_HWRNG_EXIT,
			  0, 0, 0, 0, 0, 0, &res);

	if (copied != size)
		return -EIO;

	for (i = 0; i < size; i++)
		nonzero |= dst[i];

	return nonzero ? 0 : -EIO;
}

#if defined(CONFIG_EFI_PARAMS_FROM_FDT) || defined(CONFIG_OF_EARLY_FLATTREE)
#include <linux/libfdt.h>

/**
 * exynos_trng_smc_fdt_enabled() - Check if DT enables samsung,exynos850-trng.
 * @fdt: flattened device tree blob
 *
 * Return: true if an enabled "samsung,exynos850-trng" node is present.
 */
static inline bool exynos_trng_smc_fdt_enabled(const void *fdt)
{
	static const char compat[] = "samsung,exynos850-trng";
	static const char status_prop[] = "status";
	static const char disabled[] = "disabled";
	const char *status;
	int node, len;

	if (!fdt)
		return false;

	node = fdt_node_offset_by_compatible(fdt, -1, compat);
	if (node < 0)
		return false;

	status = fdt_getprop(fdt, node, status_prop, &len);
	if (status && len >= (int)sizeof(disabled) &&
	    !memcmp(status, disabled, sizeof(disabled)))
		return false;

	return true;
}
#endif /* CONFIG_EFI_PARAMS_FROM_FDT || CONFIG_OF_EARLY_FLATTREE */
#endif /* CONFIG_ARM64 && CONFIG_ARCH_EXYNOS */

#endif /* _SOC_SAMSUNG_EXYNOS_TRNG_SMC_H */
