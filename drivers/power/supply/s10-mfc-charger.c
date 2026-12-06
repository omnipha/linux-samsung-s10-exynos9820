// SPDX-License-Identifier: GPL-2.0
/*
 * IDT P9320 wireless power receiver / transmitter driver for Galaxy S10+
 * (Exynos 9820).
 *
 * Register protocol and UNO power-up sequence ported from Samsung Electronics'
 * GPL mfc_charger.c / mfc_charger.h (LineageOS/android_kernel_samsung_exynos9820):
 *   0x0000..0x0001 : Chip ID (0x20 = IDT P9320)
 *   0x0002         : Chip revision [3:0]
 *   0x0004..0x0007 : Firmware major / minor version (16-bit LE each)
 *   0x000A..0x000B : PRMC ID
 *   0x0022..0x002A : INT_A / INT_B status & clear registers
 *   0x002B         : System operating mode (WPC basic/adv, PMA, missing)
 *   0x003C..0x0049 : ADC VOUT (mV), VRECT (mV), IOUT (mA), die temp (C), op freq (kHz)
 *   0x004E         : AP2MFC command register (bit 5 = clear interrupt)
 *   0x00D4..0x00D7 : TX min/max operating frequency (60000 / val kHz)
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/regulator/consumer.h>
#include <linux/sysfs.h>
#include <linux/unaligned.h>

#define MFC_REG_CHIP_ID_L		0x0000
#define MFC_REG_CHIP_ID_H		0x0001
#define MFC_REG_CHIP_REV		0x0002
#define MFC_REG_FW_MAJOR_L		0x0004
#define MFC_REG_FW_MINOR_L		0x0006
#define MFC_REG_PRMC_ID_L		0x000a
#define MFC_REG_INT_A_L			0x0022
#define MFC_REG_INT_A_H			0x0023
#define MFC_REG_INT_A_CLR_L		0x0026
#define MFC_REG_INT_A_CLR_H		0x0027
#define MFC_REG_INT_B			0x0028
#define MFC_REG_INT_B_CLR		0x002a
#define MFC_REG_SYS_OP_MODE		0x002b
#define MFC_REG_ADC_VOUT_L		0x003c
#define MFC_REG_ADC_VRECT_L		0x0040
#define MFC_REG_ADC_IOUT_L		0x0044
#define MFC_REG_ADC_DIE_TEMP_L		0x0046
#define MFC_REG_TRX_OP_FREQ_L		0x0048
#define MFC_REG_AP2MFC_CMD_L		0x004e
#define MFC_REG_TX_MIN_OP_FREQ_L	0x00d4
#define MFC_REG_TX_MAX_OP_FREQ_L	0x00d6

#define MFC_CHIP_ID_P9320		0x20
#define MFC_CMD_CLEAR_INT_MASK		BIT(5)
#define MFC_UNO_SETTLE_MS		200

struct s10_mfc_charger {
	struct i2c_client *client;
	struct device *dev;
	struct power_supply *psy;
	struct regulator *uno;
	struct gpio_desc *wpc_det;
	struct gpio_desc *wpc_int;
	struct gpio_desc *mst_pwr_en;
	struct mutex lock;
	int det_irq;
	int int_irq;
	bool tx_enabled;
	bool id_valid;
	u8 chip_id;
	u8 chip_rev;
	u16 fw_major;
	u16 fw_minor;
	u16 prmc_id;
};

static int s10_mfc_read(struct s10_mfc_charger *chg, u16 reg, u8 *buf, size_t len)
{
	u8 addr[2] = { reg >> 8, reg & 0xff };
	struct i2c_msg msgs[] = {
		{
			.addr = chg->client->addr,
			.len = sizeof(addr),
			.buf = addr,
		},
		{
			.addr = chg->client->addr,
			.flags = I2C_M_RD,
			.len = len,
			.buf = buf,
		},
	};
	int ret;

	ret = i2c_transfer(chg->client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret == ARRAY_SIZE(msgs))
		return 0;
	return ret < 0 ? ret : -EIO;
}

static int s10_mfc_read8(struct s10_mfc_charger *chg, u16 reg, u8 *val)
{
	return s10_mfc_read(chg, reg, val, 1);
}

static int s10_mfc_read16(struct s10_mfc_charger *chg, u16 reg, u16 *val)
{
	u8 buf[2];
	int ret;

	ret = s10_mfc_read(chg, reg, buf, sizeof(buf));
	if (ret)
		return ret;

	*val = get_unaligned_le16(buf);
	return 0;
}

static int s10_mfc_write8(struct s10_mfc_charger *chg, u16 reg, u8 val)
{
	u8 buf[3] = { reg >> 8, reg & 0xff, val };
	int ret;

	ret = i2c_master_send(chg->client, buf, sizeof(buf));
	if (ret == sizeof(buf))
		return 0;
	return ret < 0 ? ret : -EIO;
}

static bool s10_mfc_is_powered_locked(struct s10_mfc_charger *chg)
{
	if (chg->tx_enabled)
		return true;
	if (chg->wpc_det && gpiod_get_value_cansleep(chg->wpc_det) > 0)
		return true;
	return false;
}

static int s10_mfc_read_ident_locked(struct s10_mfc_charger *chg)
{
	u8 chip_id = 0, chip_rev = 0;
	u16 fw_major = 0, fw_minor = 0, prmc_id = 0;
	int ret;

	ret = s10_mfc_read8(chg, MFC_REG_CHIP_ID_L, &chip_id);
	if (ret)
		return ret;
	ret = s10_mfc_read8(chg, MFC_REG_CHIP_REV, &chip_rev);
	if (ret)
		return ret;
	ret = s10_mfc_read16(chg, MFC_REG_FW_MAJOR_L, &fw_major);
	if (ret)
		return ret;
	ret = s10_mfc_read16(chg, MFC_REG_FW_MINOR_L, &fw_minor);
	if (ret)
		return ret;
	ret = s10_mfc_read16(chg, MFC_REG_PRMC_ID_L, &prmc_id);
	if (ret)
		return ret;

	chg->chip_id = chip_id;
	chg->chip_rev = chip_rev & 0x0f;
	chg->fw_major = fw_major;
	chg->fw_minor = fw_minor;
	chg->prmc_id = prmc_id;
	chg->id_valid = true;
	return 0;
}

static void s10_mfc_clear_ints_locked(struct s10_mfc_charger *chg)
{
	u8 int_a[2] = { 0, 0 };
	u8 int_b = 0;
	u8 cmd = 0;

	if (s10_mfc_read(chg, MFC_REG_INT_A_L, int_a, sizeof(int_a)))
		return;
	if (s10_mfc_read8(chg, MFC_REG_INT_B, &int_b))
		return;

	s10_mfc_write8(chg, MFC_REG_INT_A_CLR_L, int_a[0]);
	s10_mfc_write8(chg, MFC_REG_INT_A_CLR_H, int_a[1]);
	s10_mfc_write8(chg, MFC_REG_INT_B_CLR, int_b);

	if (!s10_mfc_read8(chg, MFC_REG_AP2MFC_CMD_L, &cmd))
		s10_mfc_write8(chg, MFC_REG_AP2MFC_CMD_L,
			       cmd | MFC_CMD_CLEAR_INT_MASK);
}

static int s10_mfc_set_tx_enable(struct s10_mfc_charger *chg, bool en)
{
	int ret = 0;

	mutex_lock(&chg->lock);
	if (en == chg->tx_enabled)
		goto out_unlock;

	if (en) {
		if (!chg->uno) {
			ret = -ENODEV;
			goto out_unlock;
		}
		ret = regulator_enable(chg->uno);
		if (ret)
			goto out_unlock;

		chg->tx_enabled = true;
		msleep(MFC_UNO_SETTLE_MS);

		ret = s10_mfc_read_ident_locked(chg);
		if (ret) {
			dev_warn(chg->dev, "P9320 I2C read failed after UNO on: %d\n",
				 ret);
			regulator_disable(chg->uno);
			chg->tx_enabled = false;
			goto out_unlock;
		}
		s10_mfc_clear_ints_locked(chg);

		dev_info(chg->dev,
			 "P9320 powered via UNO: chip_id=0x%02x rev=%u fw=%04x.%04x prmc=0x%04x\n",
			 chg->chip_id, chg->chip_rev, chg->fw_major,
			 chg->fw_minor, chg->prmc_id);
	} else {
		regulator_disable(chg->uno);
		chg->tx_enabled = false;
	}

out_unlock:
	mutex_unlock(&chg->lock);
	if (!ret)
		power_supply_changed(chg->psy);
	return ret;
}

static ssize_t tx_enable_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	struct s10_mfc_charger *chg = dev_get_drvdata(dev);
	bool en;

	mutex_lock(&chg->lock);
	en = chg->tx_enabled;
	mutex_unlock(&chg->lock);

	return sysfs_emit(buf, "%d\n", en);
}

static ssize_t tx_enable_store(struct device *dev,
			       struct device_attribute *attr,
			       const char *buf, size_t count)
{
	struct s10_mfc_charger *chg = dev_get_drvdata(dev);
	bool en;
	int ret;

	ret = kstrtobool(buf, &en);
	if (ret)
		return ret;

	ret = s10_mfc_set_tx_enable(chg, en);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(tx_enable);

static ssize_t chip_id_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	struct s10_mfc_charger *chg = dev_get_drvdata(dev);
	int ret = 0;
	u8 id, rev;

	mutex_lock(&chg->lock);
	if (s10_mfc_is_powered_locked(chg))
		ret = s10_mfc_read_ident_locked(chg);
	else if (!chg->id_valid)
		ret = -ENODEV;
	id = chg->chip_id;
	rev = chg->chip_rev;
	mutex_unlock(&chg->lock);

	if (ret)
		return ret;
	return sysfs_emit(buf, "0x%02x rev=%u\n", id, rev);
}
static DEVICE_ATTR_RO(chip_id);

static ssize_t fw_version_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct s10_mfc_charger *chg = dev_get_drvdata(dev);
	int ret = 0;
	u16 maj, min, prmc;

	mutex_lock(&chg->lock);
	if (s10_mfc_is_powered_locked(chg))
		ret = s10_mfc_read_ident_locked(chg);
	else if (!chg->id_valid)
		ret = -ENODEV;
	maj = chg->fw_major;
	min = chg->fw_minor;
	prmc = chg->prmc_id;
	mutex_unlock(&chg->lock);

	if (ret)
		return ret;
	return sysfs_emit(buf, "major=0x%04x minor=0x%04x prmc=0x%04x\n",
			  maj, min, prmc);
}
static DEVICE_ATTR_RO(fw_version);

static ssize_t telemetry_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	struct s10_mfc_charger *chg = dev_get_drvdata(dev);
	u8 op_mode = 0;
	u16 vout = 0, vrect = 0, iout = 0, temp = 0, op_freq = 0;
	u16 tx_min = 0, tx_max = 0;
	int ret;

	mutex_lock(&chg->lock);
	if (!s10_mfc_is_powered_locked(chg)) {
		mutex_unlock(&chg->lock);
		return -ENODEV;
	}

	ret = s10_mfc_read8(chg, MFC_REG_SYS_OP_MODE, &op_mode);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_ADC_VOUT_L, &vout);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_ADC_VRECT_L, &vrect);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_ADC_IOUT_L, &iout);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_ADC_DIE_TEMP_L, &temp);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_TRX_OP_FREQ_L, &op_freq);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_TX_MIN_OP_FREQ_L, &tx_min);
	if (!ret)
		ret = s10_mfc_read16(chg, MFC_REG_TX_MAX_OP_FREQ_L, &tx_max);
	mutex_unlock(&chg->lock);

	if (ret)
		return ret;

	return sysfs_emit(buf,
			  "op_mode=%u vout_mv=%u vrect_mv=%u iout_ma=%u die_temp_c=%u op_freq_khz=%u tx_min_khz=%u tx_max_khz=%u\n",
			  op_mode, vout, vrect, iout, temp & 0x0fff, op_freq,
			  tx_min ? 60000 / tx_min : 0,
			  tx_max ? 60000 / tx_max : 0);
}
static DEVICE_ATTR_RO(telemetry);

static struct attribute *s10_mfc_attrs[] = {
	&dev_attr_tx_enable.attr,
	&dev_attr_chip_id.attr,
	&dev_attr_fw_version.attr,
	&dev_attr_telemetry.attr,
	NULL,
};
ATTRIBUTE_GROUPS(s10_mfc);

static enum power_supply_property s10_mfc_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_MANUFACTURER,
};

static int s10_mfc_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	struct s10_mfc_charger *chg = power_supply_get_drvdata(psy);
	u16 raw = 0;
	int ret = 0;

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = chg->wpc_det ?
			(gpiod_get_value_cansleep(chg->wpc_det) > 0) : 0;
		return 0;
	case POWER_SUPPLY_PROP_PRESENT:
		mutex_lock(&chg->lock);
		val->intval = s10_mfc_is_powered_locked(chg);
		mutex_unlock(&chg->lock);
		return 0;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = "IDT P9320";
		return 0;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = "IDT/Renesas";
		return 0;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
	case POWER_SUPPLY_PROP_CURRENT_NOW:
	case POWER_SUPPLY_PROP_TEMP:
		break;
	default:
		return -EINVAL;
	}

	mutex_lock(&chg->lock);
	if (!s10_mfc_is_powered_locked(chg)) {
		mutex_unlock(&chg->lock);
		val->intval = 0;
		return psp == POWER_SUPPLY_PROP_TEMP ? -ENODATA : 0;
	}

	if (psp == POWER_SUPPLY_PROP_VOLTAGE_NOW) {
		ret = s10_mfc_read16(chg, MFC_REG_ADC_VOUT_L, &raw);
		val->intval = raw * 1000;
	} else if (psp == POWER_SUPPLY_PROP_CURRENT_NOW) {
		ret = s10_mfc_read16(chg, MFC_REG_ADC_IOUT_L, &raw);
		val->intval = raw * 1000;
	} else {
		ret = s10_mfc_read16(chg, MFC_REG_ADC_DIE_TEMP_L, &raw);
		val->intval = (raw & 0x0fff) * 10;
	}
	mutex_unlock(&chg->lock);

	return ret;
}

static const struct power_supply_desc s10_mfc_psy_desc = {
	.name		= "wireless",
	.type		= POWER_SUPPLY_TYPE_WIRELESS,
	.properties	= s10_mfc_props,
	.num_properties	= ARRAY_SIZE(s10_mfc_props),
	.get_property	= s10_mfc_get_property,
	.no_thermal	= true,
};

static irqreturn_t s10_mfc_det_irq(int irq, void *data)
{
	struct s10_mfc_charger *chg = data;
	int det = gpiod_get_value_cansleep(chg->wpc_det);

	mutex_lock(&chg->lock);
	if (det > 0) {
		s10_mfc_read_ident_locked(chg);
		s10_mfc_clear_ints_locked(chg);
	}
	mutex_unlock(&chg->lock);

	power_supply_changed(chg->psy);
	return IRQ_HANDLED;
}

static irqreturn_t s10_mfc_int_irq(int irq, void *data)
{
	struct s10_mfc_charger *chg = data;

	mutex_lock(&chg->lock);
	if (s10_mfc_is_powered_locked(chg))
		s10_mfc_clear_ints_locked(chg);
	mutex_unlock(&chg->lock);

	power_supply_changed(chg->psy);
	return IRQ_HANDLED;
}

static int s10_mfc_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config psy_cfg = {};
	struct s10_mfc_charger *chg;
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENODEV;

	chg = devm_kzalloc(dev, sizeof(*chg), GFP_KERNEL);
	if (!chg)
		return -ENOMEM;

	chg->client = client;
	chg->dev = dev;
	mutex_init(&chg->lock);
	i2c_set_clientdata(client, chg);

	chg->uno = devm_regulator_get_optional(dev, "uno");
	if (IS_ERR(chg->uno)) {
		if (PTR_ERR(chg->uno) == -ENODEV)
			chg->uno = NULL;
		else
			return dev_err_probe(dev, PTR_ERR(chg->uno),
					     "uno regulator\n");
	}

	chg->wpc_det = devm_gpiod_get_optional(dev, "wpc-det", GPIOD_IN);
	if (IS_ERR(chg->wpc_det))
		return dev_err_probe(dev, PTR_ERR(chg->wpc_det), "wpc-det gpio\n");

	chg->wpc_int = devm_gpiod_get_optional(dev, "wpc-int", GPIOD_IN);
	if (IS_ERR(chg->wpc_int))
		return dev_err_probe(dev, PTR_ERR(chg->wpc_int), "wpc-int gpio\n");

	chg->mst_pwr_en = devm_gpiod_get_optional(dev, "mst-pwr-en",
						  GPIOD_OUT_LOW);
	if (IS_ERR(chg->mst_pwr_en))
		return dev_err_probe(dev, PTR_ERR(chg->mst_pwr_en),
				     "mst-pwr-en gpio\n");

	psy_cfg.fwnode = dev_fwnode(dev);
	psy_cfg.drv_data = chg;
	chg->psy = devm_power_supply_register(dev, &s10_mfc_psy_desc, &psy_cfg);
	if (IS_ERR(chg->psy))
		return dev_err_probe(dev, PTR_ERR(chg->psy),
				     "failed to register wireless psy\n");

	if (chg->wpc_det) {
		chg->det_irq = gpiod_to_irq(chg->wpc_det);
		if (chg->det_irq > 0) {
			ret = devm_request_threaded_irq(dev, chg->det_irq, NULL,
							s10_mfc_det_irq,
							IRQF_TRIGGER_RISING |
							IRQF_TRIGGER_FALLING |
							IRQF_ONESHOT,
							"wpc-det", chg);
			if (ret)
				return dev_err_probe(dev, ret,
						     "request wpc-det irq\n");
		}
	}

	if (chg->wpc_int) {
		chg->int_irq = gpiod_to_irq(chg->wpc_int);
		if (chg->int_irq > 0) {
			ret = devm_request_threaded_irq(dev, chg->int_irq, NULL,
							s10_mfc_int_irq,
							IRQF_TRIGGER_FALLING |
							IRQF_ONESHOT,
							"wpc-int", chg);
			if (ret)
				return dev_err_probe(dev, ret,
						     "request wpc-int irq\n");
		}
	}

	if (chg->wpc_det && gpiod_get_value_cansleep(chg->wpc_det) > 0) {
		mutex_lock(&chg->lock);
		if (!s10_mfc_read_ident_locked(chg))
			dev_info(dev,
				 "IDT P9320 ready (chip_id=0x%02x rev=%u fw=%04x.%04x)\n",
				 chg->chip_id, chg->chip_rev,
				 chg->fw_major, chg->fw_minor);
		s10_mfc_clear_ints_locked(chg);
		mutex_unlock(&chg->lock);
	} else {
		dev_info(dev, "IDT P9320 wireless charger ready (standby)\n");
	}

	return 0;
}

static void s10_mfc_remove(struct i2c_client *client)
{
	struct s10_mfc_charger *chg = i2c_get_clientdata(client);

	s10_mfc_set_tx_enable(chg, false);
}

static void s10_mfc_shutdown(struct i2c_client *client)
{
	struct s10_mfc_charger *chg = i2c_get_clientdata(client);

	s10_mfc_set_tx_enable(chg, false);
}

static const struct of_device_id s10_mfc_of_match[] = {
	{ .compatible = "idt,mfc-charger" },
	{ .compatible = "idt,p9320" },
	{ }
};
MODULE_DEVICE_TABLE(of, s10_mfc_of_match);

static struct i2c_driver s10_mfc_driver = {
	.driver = {
		.name		= "s10-mfc-charger",
		.of_match_table	= s10_mfc_of_match,
		.dev_groups	= s10_mfc_groups,
	},
	.probe		= s10_mfc_probe,
	.remove		= s10_mfc_remove,
	.shutdown	= s10_mfc_shutdown,
};
module_i2c_driver(s10_mfc_driver);

MODULE_DESCRIPTION("Galaxy S10+ IDT P9320 wireless charger driver");
MODULE_LICENSE("GPL");
