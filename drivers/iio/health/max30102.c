// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * max30102.c - Support for MAX30102 heart rate and pulse oximeter sensor
 *
 * Copyright (C) 2017 Matt Ranostay <matt.ranostay@konsulko.com>
 *
 * Support for MAX30105 optical particle sensor
 * Copyright (C) 2017 Peter Meerwald-Stadler <pmeerw@pmeerw.net>
 *
 * 7-bit I2C chip address: 0x57
 * TODO: proximity power saving feature
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/irq.h>
#include <linux/i2c.h>
#include <linux/mutex.h>
#include <linux/property.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/iio/iio.h>
#include <linux/iio/buffer.h>
#include <linux/iio/kfifo_buf.h>

#define MAX30102_DRV_NAME	"max30102"
#define MAX30102_PART_NUMBER	0x15
#define MAX86915_PART_NUMBER	0x2b

enum max30102_chip_id {
	max30102,
	max30105,
	max86915,
};

enum max3012_led_idx {
	MAX30102_LED_RED,
	MAX30102_LED_IR,
	MAX30105_LED_GREEN,
};

enum max86915_led_idx {
	MAX86915_LED_IR,
	MAX86915_LED_RED,
	MAX86915_LED_GREEN,
	MAX86915_LED_BLUE,
};

#define MAX30102_REG_INT_STATUS			0x00
#define MAX30102_REG_INT_STATUS_2		0x01
#define MAX30102_REG_INT_STATUS_PWR_RDY		BIT(0)
#define MAX30102_REG_INT_STATUS_PROX_INT	BIT(4)
#define MAX30102_REG_INT_STATUS_ALC_OVF		BIT(5)
#define MAX30102_REG_INT_STATUS_PPG_RDY		BIT(6)
#define MAX30102_REG_INT_STATUS_FIFO_RDY	BIT(7)

#define MAX30102_REG_INT_ENABLE			0x02
#define MAX30102_REG_INT_ENABLE_PROX_INT_EN	BIT(4)
#define MAX30102_REG_INT_ENABLE_ALC_OVF_EN	BIT(5)
#define MAX30102_REG_INT_ENABLE_PPG_EN		BIT(6)
#define MAX30102_REG_INT_ENABLE_FIFO_EN		BIT(7)
#define MAX30102_REG_INT_ENABLE_MASK		0xf0
#define MAX30102_REG_INT_ENABLE_MASK_SHIFT	4

#define MAX30102_REG_FIFO_WR_PTR		0x04
#define MAX30102_REG_FIFO_OVR_CTR		0x05
#define MAX30102_REG_FIFO_RD_PTR		0x06
#define MAX30102_REG_FIFO_DATA			0x07
#define MAX30102_REG_FIFO_DATA_BYTES		3

#define MAX30102_REG_FIFO_CONFIG		0x08
#define MAX30102_REG_FIFO_CONFIG_AVG_4SAMPLES	BIT(1)
#define MAX30102_REG_FIFO_CONFIG_AVG_SHIFT	5
#define MAX30102_REG_FIFO_CONFIG_ROLLS_ON	BIT(4)
#define MAX30102_REG_FIFO_CONFIG_AFULL		BIT(0)
#define MAX86915_REG_FIFO_CONFIG_AFULL_17	0x0f

#define MAX30102_REG_MODE_CONFIG		0x09
#define MAX30102_REG_MODE_CONFIG_MODE_NONE	0x00
#define MAX30102_REG_MODE_CONFIG_MODE_HR	0x02 /* red LED */
#define MAX30102_REG_MODE_CONFIG_MODE_HR_SPO2	0x03 /* red + IR LED */
#define MAX30102_REG_MODE_CONFIG_MODE_MULTI	0x07 /* multi-LED mode */
#define MAX86915_REG_MODE_CONFIG_FLEX		0x03 /* flex multi-LED mode */
#define MAX30102_REG_MODE_CONFIG_MODE_MASK	GENMASK(2, 0)
#define MAX30102_REG_MODE_CONFIG_RESET		BIT(6)
#define MAX30102_REG_MODE_CONFIG_PWR		BIT(7)

#define MAX30102_REG_MODE_CONTROL_SLOT21	0x11 /* multi-LED control */
#define MAX30102_REG_MODE_CONTROL_SLOT43	0x12
#define MAX30102_REG_MODE_CONTROL_SLOT_MASK	(GENMASK(6, 4) | GENMASK(2, 0))
#define MAX30102_REG_MODE_CONTROL_SLOT_SHIFT	4

#define MAX30102_REG_SPO2_CONFIG		0x0a
#define MAX30102_REG_SPO2_CONFIG_PULSE_411_US	0x03
#define MAX86915_REG_SPO2_CONFIG_PULSE_120_US	0x01
#define MAX30102_REG_SPO2_CONFIG_SR_400HZ	0x03
#define MAX30102_REG_SPO2_CONFIG_SR_MASK	0x07
#define MAX30102_REG_SPO2_CONFIG_SR_MASK_SHIFT	2
#define MAX30102_REG_SPO2_CONFIG_ADC_4096_STEPS	BIT(0)
#define MAX86915_REG_SPO2_CONFIG_ADC_32UA	0x03
#define MAX30102_REG_SPO2_CONFIG_ADC_MASK_SHIFT	5

#define MAX30102_REG_RED_LED_CONFIG		0x0c
#define MAX30102_REG_IR_LED_CONFIG		0x0d
#define MAX30105_REG_GREEN_LED_CONFIG		0x0e

#define MAX86915_REG_IR_LED_CONFIG		0x0c
#define MAX86915_REG_RED_LED_CONFIG		0x0d
#define MAX86915_REG_GREEN_LED_CONFIG		0x0e
#define MAX86915_REG_BLUE_LED_CONFIG		0x0f
#define MAX86915_REG_LED_RANGE			0x11
#define MAX86915_REG_LED_SEQ_1			0x13
#define MAX86915_REG_LED_SEQ_2			0x14
#define MAX86915_SAMPLE_MASK			GENMASK(18, 0)

#define MAX30102_REG_TEMP_CONFIG		0x21
#define MAX30102_REG_TEMP_CONFIG_TEMP_EN	BIT(0)

#define MAX30102_REG_TEMP_INTEGER		0x1f
#define MAX30102_REG_TEMP_FRACTION		0x20

#define MAX30102_REG_REV_ID			0xfe
#define MAX30102_REG_PART_ID			0xff

struct max30102_data {
	struct i2c_client *client;
	struct iio_dev *indio_dev;
	struct mutex lock;
	struct regmap *regmap;
	struct gpio_desc *led_boost_gpio;
	enum max30102_chip_id chip_id;

	u8 buffer[16];
	__be32 processed_buffer[4]; /* up to 4 x 19-bit (padded to 32-bits) */
};

static const struct regmap_config max30102_regmap_config = {
	.name = "max30102_regmap",

	.reg_bits = 8,
	.val_bits = 8,
};

static const unsigned long max30102_scan_masks[] = {
	BIT(MAX30102_LED_RED) | BIT(MAX30102_LED_IR),
	0
};

static const unsigned long max30105_scan_masks[] = {
	BIT(MAX30102_LED_RED) | BIT(MAX30102_LED_IR),
	BIT(MAX30102_LED_RED) | BIT(MAX30102_LED_IR) |
		BIT(MAX30105_LED_GREEN),
	0
};

#define MAX30102_INTENSITY_CHANNEL(_si, _mod) { \
		.type = IIO_INTENSITY, \
		.channel2 = _mod, \
		.modified = 1, \
		.scan_index = _si, \
		.scan_type = { \
			.sign = 'u', \
			.shift = 8, \
			.realbits = 18, \
			.storagebits = 32, \
			.endianness = IIO_BE, \
		}, \
	}

static const struct iio_chan_spec max30102_channels[] = {
	MAX30102_INTENSITY_CHANNEL(MAX30102_LED_RED, IIO_MOD_LIGHT_RED),
	MAX30102_INTENSITY_CHANNEL(MAX30102_LED_IR, IIO_MOD_LIGHT_IR),
	{
		.type = IIO_TEMP,
		.info_mask_separate =
			BIT(IIO_CHAN_INFO_RAW) | BIT(IIO_CHAN_INFO_SCALE),
		.scan_index = -1,
	},
};

static const struct iio_chan_spec max30105_channels[] = {
	MAX30102_INTENSITY_CHANNEL(MAX30102_LED_RED, IIO_MOD_LIGHT_RED),
	MAX30102_INTENSITY_CHANNEL(MAX30102_LED_IR, IIO_MOD_LIGHT_IR),
	MAX30102_INTENSITY_CHANNEL(MAX30105_LED_GREEN, IIO_MOD_LIGHT_GREEN),
	{
		.type = IIO_TEMP,
		.info_mask_separate =
			BIT(IIO_CHAN_INFO_RAW) | BIT(IIO_CHAN_INFO_SCALE),
		.scan_index = -1,
	},
};

#define MAX86915_INTENSITY_CHANNEL(_si, _mod) { \
		.type = IIO_INTENSITY, \
		.channel2 = _mod, \
		.modified = 1, \
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW), \
		.scan_index = _si, \
		.scan_type = { \
			.sign = 'u', \
			.shift = 8, \
			.realbits = 19, \
			.storagebits = 32, \
			.endianness = IIO_BE, \
		}, \
	}

static const struct iio_chan_spec max86915_channels[] = {
	MAX86915_INTENSITY_CHANNEL(MAX86915_LED_IR, IIO_MOD_LIGHT_IR),
	MAX86915_INTENSITY_CHANNEL(MAX86915_LED_RED, IIO_MOD_LIGHT_RED),
	MAX86915_INTENSITY_CHANNEL(MAX86915_LED_GREEN, IIO_MOD_LIGHT_GREEN),
	MAX86915_INTENSITY_CHANNEL(MAX86915_LED_BLUE, IIO_MOD_LIGHT_BLUE),
};

static int max30102_set_power(struct max30102_data *data, bool en)
{
	return regmap_update_bits(data->regmap, MAX30102_REG_MODE_CONFIG,
				  MAX30102_REG_MODE_CONFIG_PWR,
				  en ? 0 : MAX30102_REG_MODE_CONFIG_PWR);
}

static int max30102_set_powermode(struct max30102_data *data, u8 mode, bool en)
{
	u8 reg = mode;

	if (!en)
		reg |= MAX30102_REG_MODE_CONFIG_PWR;

	return regmap_update_bits(data->regmap, MAX30102_REG_MODE_CONFIG,
				  MAX30102_REG_MODE_CONFIG_PWR |
				  MAX30102_REG_MODE_CONFIG_MODE_MASK, reg);
}

#define MAX30102_MODE_CONTROL_LED_SLOTS(slot2, slot1) \
	((slot2 << MAX30102_REG_MODE_CONTROL_SLOT_SHIFT) | slot1)

static void max30102_set_led_boost(struct max30102_data *data, bool en)
{
	if (!data->led_boost_gpio)
		return;

	gpiod_set_value_cansleep(data->led_boost_gpio, en ? 1 : 0);
	if (en)
		usleep_range(2000, 2100);
}

static int max86915_clear_fifo(struct max30102_data *data)
{
	static const u8 zero[3] = { 0, 0, 0 };
	unsigned int val;
	int ret;

	ret = regmap_bulk_write(data->regmap, MAX30102_REG_FIFO_WR_PTR,
				zero, sizeof(zero));
	if (ret)
		return ret;

	ret = regmap_read(data->regmap, MAX30102_REG_INT_STATUS, &val);
	if (ret)
		return ret;

	return regmap_read(data->regmap, MAX30102_REG_INT_STATUS_2, &val);
}

static int max86915_program_slots(struct max30102_data *data, unsigned long mask)
{
	u8 slots[4] = { 0, 0, 0, 0 };
	int bit, idx = 0, ret;

	for_each_set_bit(bit, &mask, 4)
		slots[idx++] = bit + 1;

	if (!idx)
		return -EINVAL;

	ret = regmap_write(data->regmap, MAX86915_REG_LED_SEQ_1,
			   MAX30102_MODE_CONTROL_LED_SLOTS(slots[1], slots[0]));
	if (ret)
		return ret;

	return regmap_write(data->regmap, MAX86915_REG_LED_SEQ_2,
			    MAX30102_MODE_CONTROL_LED_SLOTS(slots[3], slots[2]));
}

static int max30102_buffer_postenable(struct iio_dev *indio_dev)
{
	struct max30102_data *data = iio_priv(indio_dev);
	int ret;
	u8 reg;

	mutex_lock(&data->lock);

	if (data->chip_id == max86915) {
		ret = max86915_program_slots(data, *indio_dev->active_scan_mask);
		if (ret)
			goto out_unlock;

		ret = max86915_clear_fifo(data);
		if (ret)
			goto out_unlock;

		max30102_set_led_boost(data, true);
		ret = max30102_set_powermode(data, MAX86915_REG_MODE_CONFIG_FLEX,
					     true);
		if (ret)
			max30102_set_led_boost(data, false);
		goto out_unlock;
	}

	switch (*indio_dev->active_scan_mask) {
	case BIT(MAX30102_LED_RED) | BIT(MAX30102_LED_IR):
		reg = MAX30102_REG_MODE_CONFIG_MODE_HR_SPO2;
		break;
	case BIT(MAX30102_LED_RED) | BIT(MAX30102_LED_IR) |
	     BIT(MAX30105_LED_GREEN):
		ret = regmap_update_bits(data->regmap,
					 MAX30102_REG_MODE_CONTROL_SLOT21,
					 MAX30102_REG_MODE_CONTROL_SLOT_MASK,
					 MAX30102_MODE_CONTROL_LED_SLOTS(2, 1));
		if (ret)
			goto out_unlock;

		ret = regmap_update_bits(data->regmap,
					 MAX30102_REG_MODE_CONTROL_SLOT43,
					 MAX30102_REG_MODE_CONTROL_SLOT_MASK,
					 MAX30102_MODE_CONTROL_LED_SLOTS(0, 3));
		if (ret)
			goto out_unlock;

		reg = MAX30102_REG_MODE_CONFIG_MODE_MULTI;
		break;
	default:
		ret = -EINVAL;
		goto out_unlock;
	}

	ret = max30102_set_powermode(data, reg, true);

out_unlock:
	mutex_unlock(&data->lock);
	return ret;
}

static int max30102_buffer_predisable(struct iio_dev *indio_dev)
{
	struct max30102_data *data = iio_priv(indio_dev);
	int ret;

	mutex_lock(&data->lock);
	ret = max30102_set_powermode(data, MAX30102_REG_MODE_CONFIG_MODE_NONE,
				     false);
	max30102_set_led_boost(data, false);
	mutex_unlock(&data->lock);

	/* Ensure any running IRQ finishes before IIO frees active_scan_mask */
	synchronize_irq(data->client->irq);
	return ret;
}

static const struct iio_buffer_setup_ops max30102_buffer_setup_ops = {
	.postenable = max30102_buffer_postenable,
	.predisable = max30102_buffer_predisable,
};

static inline int max30102_fifo_count(struct max30102_data *data)
{
	unsigned int val;
	u8 ptrs[3];
	u8 wr, ovf, rd;
	int ret;

	ret = regmap_read(data->regmap, MAX30102_REG_INT_STATUS, &val);
	if (ret)
		return ret;

	if (data->chip_id == max86915) {
		if (!(val & (MAX30102_REG_INT_STATUS_FIFO_RDY |
			     MAX30102_REG_INT_STATUS_PPG_RDY)))
			return 0;

		ret = regmap_bulk_read(data->regmap, MAX30102_REG_FIFO_WR_PTR,
				       ptrs, sizeof(ptrs));
		if (ret)
			return ret;

		wr = ptrs[0] & 0x1f;
		ovf = ptrs[1] & 0x1f;
		rd = ptrs[2] & 0x1f;

		if (ovf)
			return 32;
		if (wr != rd)
			return (wr - rd) & 0x1f;
		return (val & MAX30102_REG_INT_STATUS_FIFO_RDY) ? 32 : 0;
	}

	/* FIFO has one sample slot left */
	if (val & MAX30102_REG_INT_STATUS_FIFO_RDY)
		return 1;

	return 0;
}

#define MAX30102_COPY_DATA(i) \
	memcpy(&data->processed_buffer[(i)], \
	       &buffer[(i) * MAX30102_REG_FIFO_DATA_BYTES], \
	       MAX30102_REG_FIFO_DATA_BYTES)

static int max30102_read_measurement(struct max30102_data *data,
				     unsigned int measurements)
{
	int ret;
	u8 *buffer = (u8 *) &data->buffer;

	ret = i2c_smbus_read_i2c_block_data(data->client,
					    MAX30102_REG_FIFO_DATA,
					    measurements *
					    MAX30102_REG_FIFO_DATA_BYTES,
					    buffer);

	if (ret != measurements * MAX30102_REG_FIFO_DATA_BYTES)
		return ret < 0 ? ret : -EIO;

	switch (measurements) {
	case 4:
		MAX30102_COPY_DATA(3);
		fallthrough;
	case 3:
		MAX30102_COPY_DATA(2);
		fallthrough;
	case 2:
		MAX30102_COPY_DATA(1);
		fallthrough;
	case 1:
		MAX30102_COPY_DATA(0);
		break;
	default:
		return -EINVAL;
	}

	if (data->chip_id == max86915) {
		unsigned int i;

		for (i = 0; i < measurements; i++)
			data->processed_buffer[i] &=
				cpu_to_be32(MAX86915_SAMPLE_MASK << 8);
	}

	return 0;
}

static irqreturn_t max30102_interrupt_handler(int irq, void *private)
{
	struct iio_dev *indio_dev = private;
	struct max30102_data *data = iio_priv(indio_dev);
	const unsigned long *active_scan_mask;
	unsigned int measurements;
	int ret, cnt = 0, budget = 64;

	mutex_lock(&data->lock);

	active_scan_mask = READ_ONCE(indio_dev->active_scan_mask);
	measurements = active_scan_mask ?
		bitmap_weight(active_scan_mask,
			      iio_get_masklength(indio_dev)) : 0;

	if (!measurements) {
		unsigned int val;

		regmap_read(data->regmap, MAX30102_REG_INT_STATUS, &val);
		mutex_unlock(&data->lock);
		return IRQ_HANDLED;
	}

	while (budget-- > 0 &&
	       (cnt || (cnt = max30102_fifo_count(data)) > 0)) {
		ret = max30102_read_measurement(data, measurements);
		if (ret)
			break;

		iio_push_to_buffers(data->indio_dev, data->processed_buffer);
		cnt--;
	}

	mutex_unlock(&data->lock);

	return IRQ_HANDLED;
}

static int max30102_get_current_idx(unsigned int val, int *reg)
{
	/* each step is 0.200 mA */
	*reg = val / 200;

	return *reg > 0xff ? -EINVAL : 0;
}

static int max30102_led_init(struct max30102_data *data)
{
	struct device *dev = &data->client->dev;
	unsigned int val;
	int reg, ret;

	ret = device_property_read_u32(dev, "maxim,red-led-current-microamp", &val);
	if (ret) {
		dev_info(dev, "no red-led-current-microamp set\n");

		/* Default to 7 mA RED LED */
		val = 7000;
	}

	ret = max30102_get_current_idx(val, &reg);
	if (ret) {
		dev_err(dev, "invalid RED LED current setting %d\n", val);
		return ret;
	}

	ret = regmap_write(data->regmap, MAX30102_REG_RED_LED_CONFIG, reg);
	if (ret)
		return ret;

	if (data->chip_id == max30105) {
		ret = device_property_read_u32(dev,
			"maxim,green-led-current-microamp", &val);
		if (ret) {
			dev_info(dev, "no green-led-current-microamp set\n");

			/* Default to 7 mA green LED */
			val = 7000;
		}

		ret = max30102_get_current_idx(val, &reg);
		if (ret) {
			dev_err(dev, "invalid green LED current setting %d\n",
				val);
			return ret;
		}

		ret = regmap_write(data->regmap, MAX30105_REG_GREEN_LED_CONFIG,
				   reg);
		if (ret)
			return ret;
	}

	ret = device_property_read_u32(dev, "maxim,ir-led-current-microamp", &val);
	if (ret) {
		dev_info(dev, "no ir-led-current-microamp set\n");

		/* Default to 7 mA IR LED */
		val = 7000;
	}

	ret = max30102_get_current_idx(val, &reg);
	if (ret) {
		dev_err(dev, "invalid IR LED current setting %d\n", val);
		return ret;
	}

	return regmap_write(data->regmap, MAX30102_REG_IR_LED_CONFIG, reg);
}

struct max86915_led_cfg {
	const char *prop;
	u8 reg;
};

static const struct max86915_led_cfg max86915_leds[] = {
	{ "maxim,ir-led-current-microamp", MAX86915_REG_IR_LED_CONFIG },
	{ "maxim,red-led-current-microamp", MAX86915_REG_RED_LED_CONFIG },
	{ "maxim,green-led-current-microamp", MAX86915_REG_GREEN_LED_CONFIG },
	{ "maxim,blue-led-current-microamp", MAX86915_REG_BLUE_LED_CONFIG },
};

static int max86915_led_init(struct max30102_data *data)
{
	struct device *dev = &data->client->dev;
	unsigned int val;
	int i, reg, ret;

	ret = regmap_write(data->regmap, MAX86915_REG_LED_RANGE, 0x00);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(max86915_leds); i++) {
		if (device_property_read_u32(dev, max86915_leds[i].prop, &val))
			val = 7000;

		ret = max30102_get_current_idx(val, &reg);
		if (ret) {
			dev_err(dev, "invalid %s setting %u\n",
				max86915_leds[i].prop, val);
			return ret;
		}

		ret = regmap_write(data->regmap, max86915_leds[i].reg, reg);
		if (ret)
			return ret;
	}

	return 0;
}

static int max30102_chip_init(struct max30102_data *data)
{
	int ret;

	if (data->chip_id == max86915) {
		ret = regmap_write(data->regmap, MAX30102_REG_MODE_CONFIG,
				   MAX30102_REG_MODE_CONFIG_RESET);
		if (ret)
			return ret;

		usleep_range(1000, 2000);

		ret = max86915_clear_fifo(data);
		if (ret)
			return ret;

		ret = max86915_led_init(data);
		if (ret)
			return ret;

		/* 32 uA full-scale ADC range, 400 Hz, 120 us (19-bit) */
		ret = regmap_write(data->regmap, MAX30102_REG_SPO2_CONFIG,
				   (MAX86915_REG_SPO2_CONFIG_ADC_32UA <<
				    MAX30102_REG_SPO2_CONFIG_ADC_MASK_SHIFT) |
				   (MAX30102_REG_SPO2_CONFIG_SR_400HZ <<
				    MAX30102_REG_SPO2_CONFIG_SR_MASK_SHIFT) |
				   MAX86915_REG_SPO2_CONFIG_PULSE_120_US);
		if (ret)
			return ret;

		/* 4 samples average (100 Hz effective) + roll on */
		ret = regmap_write(data->regmap, MAX30102_REG_FIFO_CONFIG,
				   (MAX30102_REG_FIFO_CONFIG_AVG_4SAMPLES <<
				    MAX30102_REG_FIFO_CONFIG_AVG_SHIFT) |
				   MAX30102_REG_FIFO_CONFIG_ROLLS_ON |
				   MAX86915_REG_FIFO_CONFIG_AFULL_17);
		if (ret)
			return ret;

		ret = max30102_set_powermode(data,
					     MAX30102_REG_MODE_CONFIG_MODE_NONE,
					     false);
		if (ret)
			return ret;

		return regmap_update_bits(data->regmap,
					  MAX30102_REG_INT_ENABLE,
					  MAX30102_REG_INT_ENABLE_MASK,
					  MAX30102_REG_INT_ENABLE_PPG_EN);
	}

	/* setup LED current settings */
	ret = max30102_led_init(data);
	if (ret)
		return ret;

	/* configure 18-bit HR + SpO2 readings at 400Hz */
	ret = regmap_write(data->regmap, MAX30102_REG_SPO2_CONFIG,
				(MAX30102_REG_SPO2_CONFIG_ADC_4096_STEPS
				 << MAX30102_REG_SPO2_CONFIG_ADC_MASK_SHIFT) |
				(MAX30102_REG_SPO2_CONFIG_SR_400HZ
				 << MAX30102_REG_SPO2_CONFIG_SR_MASK_SHIFT) |
				 MAX30102_REG_SPO2_CONFIG_PULSE_411_US);
	if (ret)
		return ret;

	/* average 4 samples + generate FIFO interrupt */
	ret = regmap_write(data->regmap, MAX30102_REG_FIFO_CONFIG,
				(MAX30102_REG_FIFO_CONFIG_AVG_4SAMPLES
				 << MAX30102_REG_FIFO_CONFIG_AVG_SHIFT) |
				 MAX30102_REG_FIFO_CONFIG_AFULL);
	if (ret)
		return ret;

	/* enable FIFO interrupt */
	return regmap_update_bits(data->regmap, MAX30102_REG_INT_ENABLE,
				 MAX30102_REG_INT_ENABLE_MASK,
				 MAX30102_REG_INT_ENABLE_FIFO_EN);
}

static int max30102_read_temp(struct max30102_data *data, int *val)
{
	int ret;
	unsigned int reg;

	ret = regmap_read(data->regmap, MAX30102_REG_TEMP_INTEGER, &reg);
	if (ret < 0)
		return ret;
	*val = reg << 4;

	ret = regmap_read(data->regmap, MAX30102_REG_TEMP_FRACTION, &reg);
	if (ret < 0)
		return ret;

	*val |= reg & 0xf;
	*val = sign_extend32(*val, 11);

	return 0;
}

static int max30102_get_temp(struct max30102_data *data, int *val, bool en)
{
	int ret;

	if (en) {
		ret = max30102_set_power(data, true);
		if (ret)
			return ret;
	}

	/* start acquisition */
	ret = regmap_set_bits(data->regmap, MAX30102_REG_TEMP_CONFIG,
			      MAX30102_REG_TEMP_CONFIG_TEMP_EN);
	if (ret)
		goto out;

	msleep(35);
	ret = max30102_read_temp(data, val);

out:
	if (en)
		max30102_set_power(data, false);

	return ret;
}

static int max86915_read_single(struct max30102_data *data, int scan_index,
				int *val)
{
	unsigned int wr_ptr;
	u8 buf[3];
	int ret, restore_ret;

	mutex_lock(&data->lock);

	ret = regmap_update_bits(data->regmap, MAX30102_REG_INT_ENABLE,
				 MAX30102_REG_INT_ENABLE_MASK, 0);
	if (ret)
		goto out_unlock;

	ret = max86915_program_slots(data, BIT(scan_index));
	if (ret)
		goto out_restore_irq;

	ret = max86915_clear_fifo(data);
	if (ret)
		goto out_restore_irq;

	max30102_set_led_boost(data, true);
	ret = max30102_set_powermode(data, MAX86915_REG_MODE_CONFIG_FLEX, true);
	if (ret)
		goto out_poweroff;

	ret = regmap_read_poll_timeout(data->regmap, MAX30102_REG_FIFO_WR_PTR,
				       wr_ptr, wr_ptr & 0x1f,
				       2000, 100000);
	if (ret)
		goto out_poweroff;

	ret = i2c_smbus_read_i2c_block_data(data->client,
					    MAX30102_REG_FIFO_DATA,
					    sizeof(buf), buf);
	if (ret == sizeof(buf)) {
		*val = ((buf[0] << 16) | (buf[1] << 8) | buf[2]) &
		       MAX86915_SAMPLE_MASK;
		ret = 0;
	} else if (ret >= 0) {
		ret = -EIO;
	}

out_poweroff:
	max30102_set_powermode(data, MAX30102_REG_MODE_CONFIG_MODE_NONE, false);
	max30102_set_led_boost(data, false);
out_restore_irq:
	restore_ret = regmap_update_bits(data->regmap, MAX30102_REG_INT_ENABLE,
					 MAX30102_REG_INT_ENABLE_MASK,
					 MAX30102_REG_INT_ENABLE_PPG_EN);
	if (!ret)
		ret = restore_ret;
out_unlock:
	mutex_unlock(&data->lock);
	return ret;
}

static int max30102_read_raw(struct iio_dev *indio_dev,
			     struct iio_chan_spec const *chan,
			     int *val, int *val2, long mask)
{
	struct max30102_data *data = iio_priv(indio_dev);
	int ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW: {
		/*
		 * Temperature / one-shot readings can only be acquired when not
		 * actively streaming via the IIO buffer.
		 */
		IIO_DEV_GUARD_CURRENT_MODE(indio_dev);

		if (chan->type == IIO_INTENSITY && data->chip_id == max86915)
			ret = max86915_read_single(data, chan->scan_index, val);
		else if (chan->type == IIO_TEMP)
			ret = max30102_get_temp(data, val,
						!iio_buffer_enabled(indio_dev));
		else
			return -EINVAL;

		if (ret)
			return ret;

		return IIO_VAL_INT;
	}
	case IIO_CHAN_INFO_SCALE:
		if (chan->type != IIO_TEMP)
			return -EINVAL;
		*val = 1000;  /* 62.5 */
		*val2 = 16;
		return IIO_VAL_FRACTIONAL;
	default:
		return -EINVAL;
	}
}

static const struct iio_info max30102_info = {
	.read_raw = max30102_read_raw,
};

static int max30102_probe(struct i2c_client *client)
{
	const struct i2c_device_id *id = i2c_client_get_device_id(client);
	const void *match_data;
	struct max30102_data *data;
	struct iio_dev *indio_dev;
	int ret;
	unsigned int reg, expected_part;

	indio_dev = devm_iio_device_alloc(&client->dev, sizeof(*data));
	if (!indio_dev)
		return -ENOMEM;

	data = iio_priv(indio_dev);
	data->indio_dev = indio_dev;
	data->client = client;

	match_data = device_get_match_data(&client->dev);
	if (match_data)
		data->chip_id = (enum max30102_chip_id)(uintptr_t)match_data;
	else if (id)
		data->chip_id = id->driver_data;
	else
		return -ENODEV;

	indio_dev->name = (data->chip_id == max86915) ? "max86915" :
							MAX30102_DRV_NAME;
	indio_dev->info = &max30102_info;
	indio_dev->modes = INDIO_DIRECT_MODE;

	mutex_init(&data->lock);
	i2c_set_clientdata(client, indio_dev);

	switch (data->chip_id) {
	case max86915:
		indio_dev->channels = max86915_channels;
		indio_dev->num_channels = ARRAY_SIZE(max86915_channels);
		expected_part = MAX86915_PART_NUMBER;
		break;
	case max30105:
		indio_dev->channels = max30105_channels;
		indio_dev->num_channels = ARRAY_SIZE(max30105_channels);
		indio_dev->available_scan_masks = max30105_scan_masks;
		expected_part = MAX30102_PART_NUMBER;
		break;
	case max30102:
		indio_dev->channels = max30102_channels;
		indio_dev->num_channels = ARRAY_SIZE(max30102_channels);
		indio_dev->available_scan_masks = max30102_scan_masks;
		expected_part = MAX30102_PART_NUMBER;
		break;
	default:
		return -ENODEV;
	}

	ret = devm_regulator_get_enable_optional(&client->dev, "vdd");
	if (ret < 0 && ret != -ENODEV)
		return dev_err_probe(&client->dev, ret, "failed to enable vdd\n");

	data->led_boost_gpio = devm_gpiod_get_optional(&client->dev, "led-boost",
						       GPIOD_OUT_LOW);
	if (IS_ERR(data->led_boost_gpio))
		return dev_err_probe(&client->dev, PTR_ERR(data->led_boost_gpio),
				     "failed to get led-boost gpio\n");

	ret = devm_iio_kfifo_buffer_setup(&client->dev, indio_dev,
					  &max30102_buffer_setup_ops);
	if (ret)
		return ret;

	data->regmap = devm_regmap_init_i2c(client, &max30102_regmap_config);
	if (IS_ERR(data->regmap)) {
		dev_err(&client->dev, "regmap initialization failed\n");
		return PTR_ERR(data->regmap);
	}

	/* check part ID */
	ret = regmap_read(data->regmap, MAX30102_REG_PART_ID, &reg);
	if (ret)
		return ret;
	if (reg != expected_part)
		return -ENODEV;

	/* show revision ID */
	ret = regmap_read(data->regmap, MAX30102_REG_REV_ID, &reg);
	if (ret)
		return ret;
	dev_dbg(&client->dev, "max3010x/86915 revision %02x\n", reg);

	/* clear mode setting, chip shutdown */
	ret = max30102_set_powermode(data, MAX30102_REG_MODE_CONFIG_MODE_NONE,
				     false);
	if (ret)
		return ret;

	ret = max30102_chip_init(data);
	if (ret)
		return ret;

	if (client->irq <= 0) {
		dev_err(&client->dev, "no valid irq defined\n");
		return -EINVAL;
	}

	ret = devm_request_threaded_irq(&client->dev, client->irq,
					NULL, max30102_interrupt_handler,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					"max30102_irq", indio_dev);
	if (ret)
		return ret;

	return iio_device_register(indio_dev);
}

static void max30102_remove(struct i2c_client *client)
{
	struct iio_dev *indio_dev = i2c_get_clientdata(client);
	struct max30102_data *data = iio_priv(indio_dev);

	iio_device_unregister(indio_dev);
	max30102_set_power(data, false);
	max30102_set_led_boost(data, false);
}

static const struct i2c_device_id max30102_id[] = {
	{ .name = "max30101", .driver_data = max30105 },
	{ .name = "max30102", .driver_data = max30102 },
	{ .name = "max30105", .driver_data = max30105 },
	{ .name = "max86915", .driver_data = max86915 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, max30102_id);

static const struct of_device_id max30102_dt_ids[] = {
	{ .compatible = "maxim,max30101", .data = (void *)max30105 },
	{ .compatible = "maxim,max30102", .data = (void *)max30102 },
	{ .compatible = "maxim,max30105", .data = (void *)max30105 },
	{ .compatible = "maxim,max86915", .data = (void *)max86915 },
	{ }
};
MODULE_DEVICE_TABLE(of, max30102_dt_ids);

static struct i2c_driver max30102_driver = {
	.driver = {
		.name	= MAX30102_DRV_NAME,
		.of_match_table	= max30102_dt_ids,
	},
	.probe		= max30102_probe,
	.remove		= max30102_remove,
	.id_table	= max30102_id,
};
module_i2c_driver(max30102_driver);

MODULE_AUTHOR("Matt Ranostay <matt.ranostay@konsulko.com>");
MODULE_DESCRIPTION("MAX30102 heart rate/pulse oximeter and MAX30105 particle sensor driver");
MODULE_LICENSE("GPL");
