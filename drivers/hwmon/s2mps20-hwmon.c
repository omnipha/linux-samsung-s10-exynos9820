// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2015 Samsung Electronics Co., Ltd
 *
 * Hardware monitoring driver for the Samsung S2MPS20 PMIC power/current ADC
 * (scaling coefficients and ADC register sequence ported from LineageOS
 * android_kernel_samsung_exynos9820 s2mps20_powermeter.c).
 */

#include <linux/delay.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/math64.h>
#include <linux/mfd/samsung/core.h>
#include <linux/mfd/samsung/s2mps20.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

struct s2mps20_hwmon {
	struct regmap *regmap;
	struct mutex lock;
	u8 adc_reg[S2MPS20_ADC_MAX_CHANNELS];
};

static const char *const s2mps20_channel_labels[S2MPS20_ADC_MAX_CHANNELS] = {
	"BUCK1S",
	"BUCK2S",
	"BUCK3S",
};

/* Current coefficients in nA/LSB (vendor table: uA/LSB * 1000) */
static const u32 s2mps20_current_buck_coeffs[3] = {
	31250000, /* BUCK1S (BD) */
	15625000, /* BUCK2S (BS) */
	15625000, /* BUCK3S (BS) */
};

static const u32 s2mps20_current_ldo_coeffs[12] = {
	2343750, 3515625, 2343750, 1171815, 1171815, 1171815,
	2343750, 3515625, 4687500, 2343750, 1171815, 1171815,
};

/* Power coefficients in uW per MSB LSB */
static const u32 s2mps20_power_buck_coeffs[3] = {
	50000, /* BUCK1S (BD) */
	25000, /* BUCK2S (BS) */
	25000, /* BUCK3S (BS) */
};

static const u32 s2mps20_power_ldo_coeffs[12] = {
	15000, 22500,  7500,  3750,  3750,  7500,
	15000, 11250, 15000, 15000,  7500,  7500,
};

static u32 s2mps20_coeff_current(u8 reg_id)
{
	if (reg_id >= S2MPS20_ADC_BUCK_START && reg_id <= S2MPS20_ADC_BUCK_END)
		return s2mps20_current_buck_coeffs[reg_id - S2MPS20_ADC_BUCK_START];
	if (reg_id >= S2MPS20_ADC_LDO_START && reg_id <= S2MPS20_ADC_LDO_END)
		return s2mps20_current_ldo_coeffs[reg_id - S2MPS20_ADC_LDO_START];
	return 0;
}

static u32 s2mps20_coeff_power(u8 reg_id)
{
	if (reg_id >= S2MPS20_ADC_BUCK_START && reg_id <= S2MPS20_ADC_BUCK_END)
		return s2mps20_power_buck_coeffs[reg_id - S2MPS20_ADC_BUCK_START];
	if (reg_id >= S2MPS20_ADC_LDO_START && reg_id <= S2MPS20_ADC_LDO_END)
		return s2mps20_power_ldo_coeffs[reg_id - S2MPS20_ADC_LDO_START];
	return 0;
}

static int s2mps20_adc_trigger_async(struct s2mps20_hwmon *hw)
{
	int ret;

	ret = regmap_update_bits(hw->regmap, S2MPS20_PMIC_ADC_CTRL2,
				 S2MPS20_ADC_ASYNCRD_MASK,
				 S2MPS20_ADC_ASYNCRD_MASK);
	if (ret)
		return ret;

	usleep_range(2000, 2100);
	return 0;
}

static int s2mps20_adc_read_ptr(struct s2mps20_hwmon *hw, u8 ptr, u8 *val)
{
	unsigned int regval;
	int ret;

	ret = regmap_update_bits(hw->regmap, S2MPS20_PMIC_ADC_CTRL3,
				 S2MPS20_ADC_PTR_MASK | S2MPS20_ADC_EN_MASK,
				 ptr | S2MPS20_ADC_EN_MASK);
	if (ret)
		return ret;

	ret = regmap_read(hw->regmap, S2MPS20_PMIC_ADC_DATA, &regval);
	if (ret)
		return ret;

	*val = regval & 0xff;
	return 0;
}

static int s2mps20_hwmon_read(struct device *dev, enum hwmon_sensor_types type,
			      u32 attr, int channel, long *val)
{
	struct s2mps20_hwmon *hw = dev_get_drvdata(dev);
	u8 reg_id, data_l, data_h;
	u32 coeff;
	int ret;

	if (channel < 0 || channel >= S2MPS20_ADC_MAX_CHANNELS)
		return -EOPNOTSUPP;

	reg_id = hw->adc_reg[channel];

	mutex_lock(&hw->lock);
	ret = s2mps20_adc_trigger_async(hw);
	if (ret)
		goto out_unlock;

	switch (type) {
	case hwmon_curr:
		if (attr != hwmon_curr_input) {
			ret = -EOPNOTSUPP;
			goto out_unlock;
		}
		ret = s2mps20_adc_read_ptr(hw,
					   S2MPS20_ADC_CURRENT_PTR_BASE + channel,
					   &data_l);
		if (ret)
			goto out_unlock;
		coeff = s2mps20_coeff_current(reg_id);
		*val = (long)div_u64((u64)data_l * coeff + 500000ULL, 1000000U);
		break;
	case hwmon_power:
		if (attr != hwmon_power_input) {
			ret = -EOPNOTSUPP;
			goto out_unlock;
		}
		ret = s2mps20_adc_read_ptr(hw,
					   S2MPS20_ADC_POWER_PTR_BASE + 2 * channel,
					   &data_l);
		if (ret)
			goto out_unlock;
		ret = s2mps20_adc_read_ptr(hw,
					   S2MPS20_ADC_POWER_PTR_BASE + 2 * channel + 1,
					   &data_h);
		if (ret)
			goto out_unlock;
		coeff = s2mps20_coeff_power(reg_id);
		*val = (long)((((u64)data_h << 8) | data_l) * coeff >> 8);
		break;
	default:
		ret = -EOPNOTSUPP;
		break;
	}

out_unlock:
	mutex_unlock(&hw->lock);
	return ret;
}

static int s2mps20_hwmon_read_string(struct device *dev,
				     enum hwmon_sensor_types type,
				     u32 attr, int channel, const char **str)
{
	if (channel < 0 || channel >= S2MPS20_ADC_MAX_CHANNELS)
		return -EOPNOTSUPP;

	if ((type == hwmon_curr && attr == hwmon_curr_label) ||
	    (type == hwmon_power && attr == hwmon_power_label)) {
		*str = s2mps20_channel_labels[channel];
		return 0;
	}

	return -EOPNOTSUPP;
}

static umode_t s2mps20_hwmon_is_visible(const void *data,
					enum hwmon_sensor_types type,
					u32 attr, int channel)
{
	if (channel < 0 || channel >= S2MPS20_ADC_MAX_CHANNELS)
		return 0;

	switch (type) {
	case hwmon_curr:
		if (attr == hwmon_curr_input || attr == hwmon_curr_label)
			return 0444;
		break;
	case hwmon_power:
		if (attr == hwmon_power_input || attr == hwmon_power_label)
			return 0444;
		break;
	default:
		break;
	}

	return 0;
}

static const struct hwmon_channel_info *const s2mps20_hwmon_info[] = {
	HWMON_CHANNEL_INFO(curr,
			   HWMON_C_INPUT | HWMON_C_LABEL,
			   HWMON_C_INPUT | HWMON_C_LABEL,
			   HWMON_C_INPUT | HWMON_C_LABEL),
	HWMON_CHANNEL_INFO(power,
			   HWMON_P_INPUT | HWMON_P_LABEL,
			   HWMON_P_INPUT | HWMON_P_LABEL,
			   HWMON_P_INPUT | HWMON_P_LABEL),
	NULL
};

static const struct hwmon_ops s2mps20_hwmon_ops = {
	.is_visible = s2mps20_hwmon_is_visible,
	.read = s2mps20_hwmon_read,
	.read_string = s2mps20_hwmon_read_string,
};

static const struct hwmon_chip_info s2mps20_hwmon_chip_info = {
	.ops = &s2mps20_hwmon_ops,
	.info = s2mps20_hwmon_info,
};

static void s2mps20_adc_disable(void *data)
{
	struct s2mps20_hwmon *hw = data;

	regmap_update_bits(hw->regmap, S2MPS20_PMIC_ADC_CTRL3,
			   S2MPS20_ADC_EN_MASK, 0);
}

static int s2mps20_hwmon_init_adc(struct s2mps20_hwmon *hw)
{
	int i, ret;

	hw->adc_reg[0] = 0x01; /* BUCK1S */
	hw->adc_reg[1] = 0x02; /* BUCK2S */
	hw->adc_reg[2] = 0x03; /* BUCK3S */

	ret = regmap_write(hw->regmap, S2MPS20_PMIC_ADC_CTRL1,
			   S2MPS20_ADC_CTRL1_ASYNC_DEFAULT);
	if (ret)
		return ret;

	ret = regmap_update_bits(hw->regmap, S2MPS20_PMIC_ADC_CTRL2,
				 S2MPS20_ADC_CAL_EN_MASK,
				 S2MPS20_ADC_CAL_EN_MASK);
	if (ret)
		return ret;

	for (i = 0; i < S2MPS20_ADC_MAX_CHANNELS; i++) {
		ret = regmap_write(hw->regmap, S2MPS20_PMIC_ADC_CTRL3,
				   S2MPS20_ADC_MUX_PTR_BASE + i);
		if (ret)
			return ret;

		ret = regmap_write(hw->regmap, S2MPS20_PMIC_ADC_DATA,
				   hw->adc_reg[i]);
		if (ret)
			return ret;
	}

	return regmap_write(hw->regmap, S2MPS20_PMIC_ADC_CTRL3,
			    S2MPS20_ADC_EN_MASK);
}

static int s2mps20_hwmon_probe(struct platform_device *pdev)
{
	struct sec_pmic_dev *iodev = dev_get_drvdata(pdev->dev.parent);
	struct s2mps20_hwmon *hw;
	struct device *hwmon_dev;
	int ret;

	if (!iodev || !iodev->regmap_pmic)
		return -ENODEV;

	hw = devm_kzalloc(&pdev->dev, sizeof(*hw), GFP_KERNEL);
	if (!hw)
		return -ENOMEM;

	hw->regmap = iodev->regmap_pmic;
	mutex_init(&hw->lock);
	platform_set_drvdata(pdev, hw);

	ret = s2mps20_hwmon_init_adc(hw);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "failed to initialize s2mps20 ADC\n");

	ret = devm_add_action_or_reset(&pdev->dev, s2mps20_adc_disable, hw);
	if (ret)
		return ret;

	hwmon_dev = devm_hwmon_device_register_with_info(&pdev->dev, "s2mps20",
							 hw,
							 &s2mps20_hwmon_chip_info,
							 NULL);
	return PTR_ERR_OR_ZERO(hwmon_dev);
}

static void s2mps20_hwmon_shutdown(struct platform_device *pdev)
{
	struct s2mps20_hwmon *hw = platform_get_drvdata(pdev);

	if (hw)
		s2mps20_adc_disable(hw);
}

static const struct platform_device_id s2mps20_hwmon_id[] = {
	{ "s2mps20-meter", 0 },
	{ }
};
MODULE_DEVICE_TABLE(platform, s2mps20_hwmon_id);

static struct platform_driver s2mps20_hwmon_driver = {
	.driver = {
		.name = "s2mps20-meter",
	},
	.probe = s2mps20_hwmon_probe,
	.shutdown = s2mps20_hwmon_shutdown,
	.id_table = s2mps20_hwmon_id,
};
module_platform_driver(s2mps20_hwmon_driver);

MODULE_DESCRIPTION("Samsung S2MPS20 PMIC power/current hwmon driver");
MODULE_LICENSE("GPL");
