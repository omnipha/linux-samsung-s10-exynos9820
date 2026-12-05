// SPDX-License-Identifier: GPL-2.0-only
/*
 * IIO proximity driver for Semtech SX9330 capacitive SAR proximity sensor.
 *
 * Register map and beyond2lte defaults derived from Semtech / Samsung
 * LineageOS android_kernel_samsung_exynos9820 drivers/sensorhub/brcm/sx9330.{c,h}.
 */

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/i2c.h>
#include <linux/iio/events.h>
#include <linux/iio/iio.h>
#include <linux/interrupt.h>
#include <linux/math.h>
#include <linux/math64.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>

#define SX9330_DRV_NAME			"sx9330"

#define SX9330_REG_HOSTIRQSRC		0x4000
#define SX9330_REG_HOSTIRQMSK		0x4004
#define SX9330_REG_HOSTIRQCTRL		0x4008
#define SX9330_REG_AFECTRL		0x4054
#define SX9330_REG_PWM			0x4080
#define SX9330_REG_CLKGEN		0x4200
#define SX9330_REG_RESET		0x4240
#define SX9330_REG_CMD			0x4280
#define SX9330_REG_TOPSTAT0		0x4284
#define SX9330_REG_PINCFG		0x42C0
#define SX9330_REG_PINDOUT		0x42C4
#define SX9330_REG_INFO			0x42D8

#define SX9330_REG_STAT0		0x8000
#define SX9330_REG_STAT1		0x8004
#define SX9330_REG_IRQCFG0		0x800C
#define SX9330_REG_IRQCFG1		0x8010
#define SX9330_REG_IRQCFG2		0x8014
#define SX9330_REG_IRQCFG3		0x8018
#define SX9330_REG_SCANPERIOD		0x801C
#define SX9330_REG_GNRLCTRL2		0x8020

#define SX9330_REG_AFEPARAMSPH0		0x8024
#define SX9330_REG_AFEPHPH0		0x8028
#define SX9330_REG_AFEPARAMSPH1		0x802C
#define SX9330_REG_AFEPHPH1		0x8030

#define SX9330_REG_ADCFILTPH0		0x8064
#define SX9330_REG_AVGBFILTPH0		0x8068
#define SX9330_REG_AVGAFILTPH0		0x806C
#define SX9330_REG_ADVDIG0PH0		0x8070
#define SX9330_REG_ADVDIG1PH0		0x8074
#define SX9330_REG_ADVDIG2PH0		0x8078
#define SX9330_REG_ADVDIG3PH0		0x807C
#define SX9330_REG_ADVDIG4PH0		0x8080

#define SX9330_REG_ADCFILTPH1		0x8084
#define SX9330_REG_AVGBFILTPH1		0x8088
#define SX9330_REG_AVGAFILTPH1		0x808C
#define SX9330_REG_ADVDIG0PH1		0x8090
#define SX9330_REG_ADVDIG1PH1		0x8094
#define SX9330_REG_ADVDIG2PH1		0x8098
#define SX9330_REG_ADVDIG3PH1		0x809C
#define SX9330_REG_ADVDIG4PH1		0x80A0

#define SX9330_REG_REFCORRA		0x8174
#define SX9330_REG_REFCORRB		0x8178
#define SX9330_REG_AUTOFREQ0		0x81AC
#define SX9330_REG_AUTOFREQ1		0x81B0

#define SX9330_REG_USEPH0		0x81B4
#define SX9330_REG_AVGPH0		0x81D4
#define SX9330_REG_DIFFPH0		0x81F4
#define SX9330_REG_DBGVARSEL		0x8214

#define SX9330_PHASE_STRIDE		0x20
#define SX9330_AFE_STRIDE		0x08
#define SX9330_NUM_PHASES		2

#define SX9330_INFO_CHIP_ID_MASK	GENMASK(15, 8)
#define SX9330_CHIP_ID_SX9330		0x30
#define SX9330_CHIP_ID_SX9334		0x34

#define SX9330_SOFTRESET_VAL		0x000000DE
#define SX9330_CMD_PHEN			0x0000000F
#define SX9330_CMD_COMPEN		0x0000000E
#define SX9330_CMD_EN_SLEEP		0x0000000D

#define SX9330_TOPSTAT0_CMDBUSY		BIT(0)
#define SX9330_STAT1_CONVSTAT		BIT(7)
#define SX9330_STAT0_PROX_SHIFT		24

#define SX9330_IRQ_TOUCH		BIT(6)
#define SX9330_IRQ_RELEASE		BIT(5)
#define SX9330_IRQ_COMP			BIT(4)
#define SX9330_IRQ_EVENT_MASK		(SX9330_IRQ_TOUCH | SX9330_IRQ_RELEASE)

#define SX9330_PROXTHRESH_MASK		GENMASK(15, 8)
#define SX9330_OFFSET_MASK		GENMASK(14, 0)
#define SX9330_SCANPERIOD_MASK		GENMASK(11, 0)

/* Nominal 4 MHz oscillator / 8192 = 488.28125 Hz (~2.048 ms per tick) */
#define SX9330_TICK_HZ_NUM		4000000
#define SX9330_TICK_HZ_DEN		8192

struct sx9330_data {
	struct regmap *regmap;
	struct iio_dev *indio_dev;
	struct regulator *vdd;
	struct mutex lock;
	bool vdd_enabled;
	bool event_enabled;
	u8 prev_prox_state;
};

static const struct reg_sequence sx9330_init_seq[] = {
	{ SX9330_REG_AFECTRL, 0x00000400 },
	{ SX9330_REG_PWM, 0x80804000 },
	{ SX9330_REG_CLKGEN, 0x00000008 },
	{ SX9330_REG_PINCFG, 0x08000000 },
	{ SX9330_REG_PINDOUT, 0x00000000 },
	{ SX9330_REG_IRQCFG0, 0x00000000 },
	{ SX9330_REG_IRQCFG1, 0x00000000 },
	{ SX9330_REG_IRQCFG2, 0x00000000 },
	{ SX9330_REG_IRQCFG3, 0x00000000 },
	{ SX9330_REG_SCANPERIOD, 0x00000032 },
	{ SX9330_REG_GNRLCTRL2, 0x00FF0002 },
	{ SX9330_REG_AFEPARAMSPH0, 0x0000021F },
	{ SX9330_REG_AFEPHPH0, 0x3FBB8548 },
	{ SX9330_REG_ADCFILTPH0, 0x0510101D },
	{ SX9330_REG_AVGBFILTPH0, 0x60600B00 },
	{ SX9330_REG_AVGAFILTPH0, 0x00000000 },
	{ SX9330_REG_ADVDIG0PH0, 0x00000000 },
	{ SX9330_REG_ADVDIG1PH0, 0x00706447 },
	{ SX9330_REG_ADVDIG2PH0, 0x15050200 },
	{ SX9330_REG_ADVDIG3PH0, 0x00000000 },
	{ SX9330_REG_ADVDIG4PH0, 0x00000000 },
	{ SX9330_REG_AFEPARAMSPH1, 0x00001E07 },
	{ SX9330_REG_AFEPHPH1, 0x00140000 },
	{ SX9330_REG_ADCFILTPH1, 0x00104B25 },
	{ SX9330_REG_AVGBFILTPH1, 0x60600E00 },
	{ SX9330_REG_AVGAFILTPH1, 0x00000000 },
	{ SX9330_REG_ADVDIG0PH1, 0x00000000 },
	{ SX9330_REG_ADVDIG1PH1, 0x00000000 },
	{ SX9330_REG_ADVDIG2PH1, 0x00000000 },
	{ SX9330_REG_ADVDIG3PH1, 0x00000000 },
	{ SX9330_REG_ADVDIG4PH1, 0x00000000 },
	{ SX9330_REG_REFCORRA, 0x00000000 },
	{ SX9330_REG_REFCORRB, 0x00000000 },
	{ SX9330_REG_AUTOFREQ0, 0x000000FF },
	{ SX9330_REG_AUTOFREQ1, 0x0000000E },
	{ SX9330_REG_HOSTIRQMSK, 0x00000000 },
	{ SX9330_REG_HOSTIRQCTRL, 0x00000000 },
	{ SX9330_REG_DBGVARSEL, 0x01B00008 },
};

static const struct regmap_config sx9330_regmap_config = {
	.reg_bits = 16,
	.val_bits = 32,
	.reg_format_endian = REGMAP_ENDIAN_BIG,
	.val_format_endian = REGMAP_ENDIAN_BIG,
	.max_register = SX9330_REG_DBGVARSEL,
};

static const struct iio_event_spec sx9330_events[] = {
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_EITHER,
		.mask_separate = BIT(IIO_EV_INFO_VALUE) |
				 BIT(IIO_EV_INFO_ENABLE),
	},
};

#define SX9330_CHANNEL(_idx) {						\
	.type = IIO_PROXIMITY,						\
	.indexed = 1,							\
	.channel = _idx,						\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |			\
			      BIT(IIO_CHAN_INFO_AVERAGE_RAW) |		\
			      BIT(IIO_CHAN_INFO_OFFSET),		\
	.info_mask_shared_by_all = BIT(IIO_CHAN_INFO_SAMP_FREQ),	\
	.event_spec = (_idx == 1) ? sx9330_events : NULL,		\
	.num_event_specs = (_idx == 1) ? ARRAY_SIZE(sx9330_events) : 0,	\
}

static const struct iio_chan_spec sx9330_channels[] = {
	SX9330_CHANNEL(0),
	SX9330_CHANNEL(1),
};

static int sx9330_send_cmd(struct sx9330_data *data, u32 cmd)
{
	unsigned int status;
	int ret;

	ret = regmap_read_poll_timeout(data->regmap, SX9330_REG_TOPSTAT0,
				       status,
				       !(status & SX9330_TOPSTAT0_CMDBUSY),
				       2000, 100000);
	if (ret)
		return ret;

	ret = regmap_write(data->regmap, SX9330_REG_CMD, cmd);
	if (ret)
		return ret;

	return regmap_read_poll_timeout(data->regmap, SX9330_REG_STAT1,
					status,
					!(status & SX9330_STAT1_CONVSTAT),
					2000, 100000);
}

static int sx9330_read_signed_phase(struct sx9330_data *data, unsigned int reg,
				    int *val)
{
	unsigned int raw;
	int ret;

	ret = regmap_read(data->regmap, reg, &raw);
	if (ret)
		return ret;

	/* 22-bit two's complement sample resides in bits [31:10]. */
	*val = (s32)raw >> 10;
	return IIO_VAL_INT;
}

static int sx9330_read_raw(struct iio_dev *indio_dev,
			   const struct iio_chan_spec *chan,
			   int *val, int *val2, long mask)
{
	struct sx9330_data *data = iio_priv(indio_dev);
	unsigned int regval;
	int ret;

	if (chan->channel >= SX9330_NUM_PHASES)
		return -EINVAL;

	mutex_lock(&data->lock);
	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		ret = sx9330_read_signed_phase(data,
					       SX9330_REG_USEPH0 +
					       chan->channel * sizeof(u32),
					       val);
		break;
	case IIO_CHAN_INFO_AVERAGE_RAW:
		ret = sx9330_read_signed_phase(data,
					       SX9330_REG_AVGPH0 +
					       chan->channel * sizeof(u32),
					       val);
		break;
	case IIO_CHAN_INFO_OFFSET:
		ret = regmap_read(data->regmap,
				  SX9330_REG_AFEPHPH0 +
				  chan->channel * SX9330_AFE_STRIDE,
				  &regval);
		if (!ret) {
			*val = FIELD_GET(SX9330_OFFSET_MASK, regval);
			ret = IIO_VAL_INT;
		}
		break;
	case IIO_CHAN_INFO_SAMP_FREQ:
		ret = regmap_read(data->regmap, SX9330_REG_SCANPERIOD, &regval);
		if (!ret) {
			unsigned int period = FIELD_GET(SX9330_SCANPERIOD_MASK,
							regval);
			if (!period) {
				*val = 0;
				ret = IIO_VAL_INT;
			} else {
				*val = SX9330_TICK_HZ_NUM;
				*val2 = period * SX9330_TICK_HZ_DEN;
				ret = IIO_VAL_FRACTIONAL;
			}
		}
		break;
	default:
		ret = -EINVAL;
		break;
	}
	mutex_unlock(&data->lock);

	return ret;
}

static int sx9330_write_raw(struct iio_dev *indio_dev,
			    const struct iio_chan_spec *chan,
			    int val, int val2, long mask)
{
	struct sx9330_data *data = iio_priv(indio_dev);
	u64 freq_uhz, denom;
	unsigned int period;
	int ret;

	if (mask != IIO_CHAN_INFO_SAMP_FREQ)
		return -EINVAL;
	if (val < 0 || val2 < 0 || (val == 0 && val2 == 0))
		return -EINVAL;

	freq_uhz = (u64)val * 1000000ULL + (u64)val2;
	/*
	 * period = round_closest(TICK_HZ_NUM * 1e6 / (freq_uhz * TICK_HZ_DEN)).
	 * Use 64-bit division because denom exceeds U32_MAX above ~0.52 Hz, and
	 * cap at the 1-tick ceiling (4000000 * 1e6 / 8192 = 488281250 uHz) so
	 * denom cannot overflow u64.
	 */
	if (freq_uhz >= 488281250ULL) {
		period = 1;
	} else {
		denom = freq_uhz * SX9330_TICK_HZ_DEN;
		period = clamp_t(u64,
				 DIV64_U64_ROUND_CLOSEST((u64)SX9330_TICK_HZ_NUM * 1000000ULL,
							 denom),
				 1, SX9330_SCANPERIOD_MASK);
	}

	mutex_lock(&data->lock);
	ret = regmap_update_bits(data->regmap, SX9330_REG_SCANPERIOD,
				 SX9330_SCANPERIOD_MASK, period);
	mutex_unlock(&data->lock);

	return ret;
}

static int sx9330_read_event_value(struct iio_dev *indio_dev,
				   const struct iio_chan_spec *chan,
				   enum iio_event_type type,
				   enum iio_event_direction dir,
				   enum iio_event_info info,
				   int *val, int *val2)
{
	struct sx9330_data *data = iio_priv(indio_dev);
	unsigned int regval, raw;
	int ret;

	if (type != IIO_EV_TYPE_THRESH || info != IIO_EV_INFO_VALUE)
		return -EINVAL;

	mutex_lock(&data->lock);
	ret = regmap_read(data->regmap,
			  SX9330_REG_ADCFILTPH0 +
			  chan->channel * SX9330_PHASE_STRIDE,
			  &regval);
	mutex_unlock(&data->lock);
	if (ret)
		return ret;

	raw = FIELD_GET(SX9330_PROXTHRESH_MASK, regval);
	*val = (raw * raw) / 2;

	return IIO_VAL_INT;
}

static int sx9330_write_event_value(struct iio_dev *indio_dev,
				    const struct iio_chan_spec *chan,
				    enum iio_event_type type,
				    enum iio_event_direction dir,
				    enum iio_event_info info,
				    int val, int val2)
{
	struct sx9330_data *data = iio_priv(indio_dev);
	unsigned int raw;
	int ret;

	if (type != IIO_EV_TYPE_THRESH || info != IIO_EV_INFO_VALUE || val < 0)
		return -EINVAL;

	if (val >= (0xff * 0xff) / 2)
		raw = 0xff;
	else if (!val)
		raw = 0;
	else
		raw = int_sqrt((unsigned long)val * 2UL + 1UL);

	mutex_lock(&data->lock);
	ret = regmap_update_bits(data->regmap,
				 SX9330_REG_ADCFILTPH0 +
				 chan->channel * SX9330_PHASE_STRIDE,
				 SX9330_PROXTHRESH_MASK,
				 FIELD_PREP(SX9330_PROXTHRESH_MASK, raw));
	mutex_unlock(&data->lock);

	return ret;
}

static int sx9330_read_event_config(struct iio_dev *indio_dev,
				    const struct iio_chan_spec *chan,
				    enum iio_event_type type,
				    enum iio_event_direction dir)
{
	struct sx9330_data *data = iio_priv(indio_dev);
	int enabled;

	mutex_lock(&data->lock);
	enabled = data->event_enabled;
	mutex_unlock(&data->lock);

	return enabled;
}

static int sx9330_write_event_config(struct iio_dev *indio_dev,
				     const struct iio_chan_spec *chan,
				     enum iio_event_type type,
				     enum iio_event_direction dir,
				     bool state)
{
	struct sx9330_data *data = iio_priv(indio_dev);
	unsigned int irqsrc, stat0;
	int ret = 0;

	mutex_lock(&data->lock);
	if (state == data->event_enabled)
		goto out_unlock;

	if (state) {
		ret = regmap_read(data->regmap, SX9330_REG_STAT0, &stat0);
		if (ret)
			goto out_unlock;
		data->prev_prox_state = (stat0 >> SX9330_STAT0_PROX_SHIFT) &
					BIT(chan->channel);

		/* Clear any latched interrupt before unmasking. */
		regmap_read(data->regmap, SX9330_REG_HOSTIRQSRC, &irqsrc);
		ret = regmap_write(data->regmap, SX9330_REG_HOSTIRQMSK,
				   SX9330_IRQ_EVENT_MASK);
	} else {
		ret = regmap_write(data->regmap, SX9330_REG_HOSTIRQMSK, 0);
	}

	if (!ret)
		data->event_enabled = state;

out_unlock:
	mutex_unlock(&data->lock);
	return ret;
}

static irqreturn_t sx9330_irq_thread(int irq, void *private)
{
	struct iio_dev *indio_dev = private;
	struct sx9330_data *data = iio_priv(indio_dev);
	unsigned int irqsrc, stat0;
	u8 prox;
	int ret;

	mutex_lock(&data->lock);
	ret = regmap_read(data->regmap, SX9330_REG_HOSTIRQSRC, &irqsrc);
	if (ret || !(irqsrc & SX9330_IRQ_EVENT_MASK)) {
		mutex_unlock(&data->lock);
		return ret ? IRQ_NONE : IRQ_HANDLED;
	}

	if (!data->event_enabled) {
		mutex_unlock(&data->lock);
		return IRQ_HANDLED;
	}

	ret = regmap_read(data->regmap, SX9330_REG_STAT0, &stat0);
	if (!ret) {
		prox = (stat0 >> SX9330_STAT0_PROX_SHIFT) & BIT(1);
		if (prox != data->prev_prox_state ||
		    (irqsrc & SX9330_IRQ_EVENT_MASK)) {
			enum iio_event_direction dir = prox ?
				IIO_EV_DIR_RISING : IIO_EV_DIR_FALLING;

			iio_push_event(indio_dev,
				       IIO_UNMOD_EVENT_CODE(IIO_PROXIMITY, 1,
							    IIO_EV_TYPE_THRESH,
							    dir),
				       iio_get_time_ns(indio_dev));
			data->prev_prox_state = prox;
		}
	}
	mutex_unlock(&data->lock);

	return IRQ_HANDLED;
}

static const struct iio_info sx9330_info = {
	.read_raw = sx9330_read_raw,
	.write_raw = sx9330_write_raw,
	.read_event_value = sx9330_read_event_value,
	.write_event_value = sx9330_write_event_value,
	.read_event_config = sx9330_read_event_config,
	.write_event_config = sx9330_write_event_config,
};

static int sx9330_init_chip(struct sx9330_data *data)
{
	unsigned int info, chip_id, irqsrc;
	int ret;

	ret = regmap_read(data->regmap, SX9330_REG_INFO, &info);
	if (ret)
		return ret;

	chip_id = FIELD_GET(SX9330_INFO_CHIP_ID_MASK, info);
	if (chip_id != SX9330_CHIP_ID_SX9330 &&
	    chip_id != SX9330_CHIP_ID_SX9334) {
		dev_err(regmap_get_device(data->regmap),
			"unexpected chip ID 0x%02x (info=0x%08x)\n",
			chip_id, info);
		return -ENODEV;
	}

	ret = regmap_write(data->regmap, SX9330_REG_RESET,
			   SX9330_SOFTRESET_VAL);
	if (ret)
		return ret;

	msleep(30);

	ret = regmap_multi_reg_write(data->regmap, sx9330_init_seq,
				     ARRAY_SIZE(sx9330_init_seq));
	if (ret)
		return ret;

	ret = sx9330_send_cmd(data, SX9330_CMD_PHEN);
	if (ret)
		return ret;

	ret = sx9330_send_cmd(data, SX9330_CMD_COMPEN);
	if (ret)
		return ret;

	regmap_read(data->regmap, SX9330_REG_HOSTIRQSRC, &irqsrc);

	dev_info(regmap_get_device(data->regmap),
		 "SX9330 initialized (chip_id=0x%02x, info=0x%08x)\n",
		 chip_id, info);

	return 0;
}

static void sx9330_power_off(struct sx9330_data *data)
{
	mutex_lock(&data->lock);
	if (data->regmap) {
		regmap_write(data->regmap, SX9330_REG_HOSTIRQMSK, 0);
		sx9330_send_cmd(data, SX9330_CMD_EN_SLEEP);
	}
	if (data->vdd_enabled) {
		regulator_disable(data->vdd);
		data->vdd_enabled = false;
	}
	mutex_unlock(&data->lock);
}

static void sx9330_remove_action(void *arg)
{
	sx9330_power_off(arg);
}

static int sx9330_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct iio_dev *indio_dev;
	struct sx9330_data *data;
	struct regulator *vdd;
	struct regmap *regmap;
	int ret;

	indio_dev = devm_iio_device_alloc(dev, sizeof(*data));
	if (!indio_dev)
		return -ENOMEM;

	data = iio_priv(indio_dev);
	data->indio_dev = indio_dev;
	mutex_init(&data->lock);
	i2c_set_clientdata(client, data);

	vdd = devm_regulator_get_optional(dev, "vdd");
	if (IS_ERR(vdd)) {
		ret = PTR_ERR(vdd);
		if (ret != -ENODEV)
			return dev_err_probe(dev, ret, "failed to get vdd supply\n");
	} else {
		data->vdd = vdd;
		ret = regulator_enable(data->vdd);
		if (ret)
			return dev_err_probe(dev, ret, "failed to enable vdd supply\n");
		data->vdd_enabled = true;
		msleep(20);
	}

	ret = devm_add_action_or_reset(dev, sx9330_remove_action, data);
	if (ret)
		return ret;

	regmap = devm_regmap_init_i2c(client, &sx9330_regmap_config);
	if (IS_ERR(regmap))
		return dev_err_probe(dev, PTR_ERR(regmap),
				     "failed to initialize regmap\n");
	data->regmap = regmap;

	ret = sx9330_init_chip(data);
	if (ret)
		return dev_err_probe(dev, ret, "failed to initialize SX9330\n");

	indio_dev->name = SX9330_DRV_NAME;
	indio_dev->info = &sx9330_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->channels = sx9330_channels;
	indio_dev->num_channels = ARRAY_SIZE(sx9330_channels);

	if (client->irq) {
		ret = devm_request_threaded_irq(dev, client->irq,
						NULL, sx9330_irq_thread,
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						"sx9330_irq", indio_dev);
		if (ret)
			return dev_err_probe(dev, ret,
					     "failed to request IRQ\n");
	}

	return devm_iio_device_register(dev, indio_dev);
}

static void sx9330_shutdown(struct i2c_client *client)
{
	struct sx9330_data *data = i2c_get_clientdata(client);

	if (!data)
		return;
	if (client->irq)
		disable_irq(client->irq);
	sx9330_power_off(data);
}

static const struct i2c_device_id sx9330_id[] = {
	{ "sx9330" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, sx9330_id);

static const struct of_device_id sx9330_of_match[] = {
	{ .compatible = "semtech,sx9330" },
	{ }
};
MODULE_DEVICE_TABLE(of, sx9330_of_match);

static struct i2c_driver sx9330_driver = {
	.driver = {
		.name = SX9330_DRV_NAME,
		.of_match_table = sx9330_of_match,
	},
	.probe = sx9330_probe,
	.shutdown = sx9330_shutdown,
	.id_table = sx9330_id,
};
module_i2c_driver(sx9330_driver);

MODULE_DESCRIPTION("Semtech SX9330 capacitive SAR proximity sensor driver");
MODULE_LICENSE("GPL");
