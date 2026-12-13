// SPDX-License-Identifier: GPL-2.0
/*
 * STM32 OIS & variable aperture MCU driver for Galaxy S10+ (Exynos 9820).
 *
 * Register protocol ported from Samsung Electronics' GPL
 * fimc-is-device-ois_mcu.c (LineageOS/android_kernel_samsung_exynos9820):
 *   0x00F8 / 0x007C : hardware / vendor firmware version (4 bytes each)
 *   0x0000 / 0x0002 : OIS servo enable (0/1) and mode (still/video/center/...)
 *   0x00BE          : OIS channel select (1=wide, 2=tele, 3=both)
 *   0x0061 / 0x0063 : rear wide variable aperture control (1=f/2.4, 2=f/1.5)
 *   0x002C          : aperture hall sensor readback (after 0x0061 = 0x10)
 *   0x0014 / 0x0004 : gyro self-test trigger/status + 0x00EC..0x00EF logs
 *   0x0050..0x005B  : OIS sine-wave actuator test + 0x00E4..0x00EA results
 */
#include <linux/ctype.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/sysfs.h>
#include <linux/unaligned.h>

#include "s10-cam-bus.h"

#define OIS_REG_SERVO_EN		0x0000
#define OIS_REG_STATUS			0x0001
#define OIS_REG_MODE			0x0002
#define OIS_REG_GYRO_ST_STATUS		0x0004
#define OIS_REG_GYRO_ST_TRIG		0x0014
#define OIS_REG_APERTURE_HALL		0x002c
#define OIS_REG_SINE_TRIG		0x0050
#define OIS_REG_SINE_RESULT		0x0051
#define OIS_REG_SINE_THRESH_WIDE	0x0052
#define OIS_REG_SINE_ERR_CNT		0x0053
#define OIS_REG_SINE_FREQ		0x0054
#define OIS_REG_SINE_AMP		0x0055
#define OIS_REG_SINE_PULSE		0x0056
#define OIS_REG_SINE_CYCLE		0x0057
#define OIS_REG_SINE_THRESH_TELE	0x005b
#define OIS_REG_APERTURE_CMD		0x0061
#define OIS_REG_APERTURE_VAL		0x0063
#define OIS_REG_VDRINFO			0x007c
#define OIS_REG_SEL			0x00be
#define OIS_REG_SINE_X_CNT		0x00e4
#define OIS_REG_SINE_Y_CNT		0x00e6
#define OIS_REG_SINE_X_AMP		0x00e8
#define OIS_REG_SINE_Y_AMP		0x00ea
#define OIS_REG_GYRO_ST_X		0x00ec
#define OIS_REG_GYRO_ST_Y		0x00ee
#define OIS_REG_HWVER			0x00f8

#define OIS_APERTURE_CMD_SET		0x01
#define OIS_APERTURE_CMD_HALL		0x10
#define OIS_APERTURE_F2_4		1
#define OIS_APERTURE_F1_5		2

#define OIS_SEL_WIDE			1
#define OIS_SEL_TELE			2
#define OIS_SEL_BOTH			3

#define OIS_AUTOSUSPEND_MS		500
#define OIS_RESET_SETTLE_US		20000
#define OIS_APERTURE_SETTLE_MS		20

struct s10_ois_mode_entry {
	const char *name;
	u8 reg_val;
};

static const struct s10_ois_mode_entry s10_ois_modes[] = {
	{ "still",	0x00 },
	{ "video",	0x01 },
	{ "centering",	0x05 },
	{ "zoom",	0x13 },
	{ "vdis",	0x14 },
};

struct s10_ois_mcu {
	struct i2c_client *client;
	struct regulator *vddd;
	struct regulator *vm;
	struct regulator *vddio;
	struct regulator *vddaf;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *boot0_gpio;
	struct s10_cam_bus_client *bus_pins;
	struct mutex lock;
	char hw_ver[5];
	char fw_ver[5];
	u8 ois_select;
	int mode_idx; /* -1 when off */
	u8 aperture_val; /* 0 = unknown, 1 = f/2.4, 2 = f/1.5 */
	bool ois_active;
};

static int s10_ois_read(struct s10_ois_mcu *mcu, u16 reg, u8 *buf, size_t len)
{
	u8 addr[2] = { reg >> 8, reg & 0xff };
	struct i2c_msg msgs[] = {
		{
			.addr = mcu->client->addr,
			.len = sizeof(addr),
			.buf = addr,
		},
		{
			.addr = mcu->client->addr,
			.flags = I2C_M_RD,
			.len = len,
			.buf = buf,
		},
	};
	int ret;

	ret = i2c_transfer(mcu->client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret == ARRAY_SIZE(msgs))
		return 0;
	return ret < 0 ? ret : -EIO;
}

static int s10_ois_write8(struct s10_ois_mcu *mcu, u16 reg, u8 val)
{
	u8 buf[3] = { reg >> 8, reg & 0xff, val };
	int ret;

	ret = i2c_master_send(mcu->client, buf, sizeof(buf));
	if (ret == sizeof(buf))
		return 0;
	return ret < 0 ? ret : -EIO;
}

static int s10_ois_poll_zero(struct s10_ois_mcu *mcu, u16 reg,
			     unsigned int step_ms, unsigned int retries)
{
	u8 val = 0;
	unsigned int i;
	int ret;

	for (i = 0; i <= retries; i++) {
		ret = s10_ois_read(mcu, reg, &val, 1);
		if (ret)
			return ret;
		if (!val)
			return 0;
		msleep(step_ms);
	}

	return -ETIMEDOUT;
}

static int s10_ois_set_aperture_hw(struct s10_ois_mcu *mcu, u8 val)
{
	int ret;

	ret = s10_ois_poll_zero(mcu, OIS_REG_APERTURE_CMD, 5, 10);
	if (ret)
		return ret;
	ret = s10_ois_write8(mcu, OIS_REG_APERTURE_VAL, val);
	if (ret)
		return ret;
	ret = s10_ois_write8(mcu, OIS_REG_APERTURE_CMD, OIS_APERTURE_CMD_SET);
	if (ret)
		return ret;
	ret = s10_ois_poll_zero(mcu, OIS_REG_APERTURE_CMD, 5, 10);
	if (ret)
		return ret;

	msleep(OIS_APERTURE_SETTLE_MS);
	WRITE_ONCE(mcu->aperture_val, val);
	return 0;
}

static int s10_ois_power_on(struct device *dev)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 aperture;
	int ret;

	gpiod_set_value_cansleep(mcu->boot0_gpio, 0);
	gpiod_set_value_cansleep(mcu->reset_gpio, 0);

	if (mcu->vddio) {
		ret = regulator_enable(mcu->vddio);
		if (ret)
			return ret;
	}
	if (mcu->vddaf) {
		ret = regulator_enable(mcu->vddaf);
		if (ret)
			goto err_vddio;
	}
	ret = regulator_enable(mcu->vm);
	if (ret)
		goto err_vddaf;

	ret = regulator_enable(mcu->vddd);
	if (ret)
		goto err_vm;
	usleep_range(1000, 1500);

	ret = s10_cam_bus_pins_acquire(mcu->bus_pins);
	if (ret)
		goto err_vddd;

	gpiod_set_value_cansleep(mcu->reset_gpio, 1);
	usleep_range(OIS_RESET_SETTLE_US, OIS_RESET_SETTLE_US + 2000);

	/*
	 * Resetting the STM32 MCU parks the dual-aperture blade at f/2.4;
	 * re-apply the configured aperture on runtime resume so hardware and
	 * sysfs stay in sync across autosuspend cycles.
	 */
	aperture = READ_ONCE(mcu->aperture_val);
	if (aperture) {
		ret = s10_ois_set_aperture_hw(mcu, aperture);
		if (ret) {
			dev_warn(dev, "aperture restore failed: %d\n", ret);
			WRITE_ONCE(mcu->aperture_val, 0);
		}
	}
	return 0;

err_vddd:
	regulator_disable(mcu->vddd);
err_vm:
	regulator_disable(mcu->vm);
err_vddaf:
	if (mcu->vddaf)
		regulator_disable(mcu->vddaf);
err_vddio:
	if (mcu->vddio)
		regulator_disable(mcu->vddio);
	return ret;
}

static int s10_ois_power_off(struct device *dev)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);

	gpiod_set_value_cansleep(mcu->reset_gpio, 0);
	s10_cam_bus_pins_release(mcu->bus_pins);
	regulator_disable(mcu->vddd);
	regulator_disable(mcu->vm);
	if (mcu->vddaf)
		regulator_disable(mcu->vddaf);
	if (mcu->vddio)
		regulator_disable(mcu->vddio);
	return 0;
}

static void s10_ois_sanitize_tag(char *dst, const u8 *src, bool reverse)
{
	int i;

	for (i = 0; i < 4; i++) {
		u8 ch = src[reverse ? 3 - i : i];

		dst[i] = isprint(ch) ? ch : '?';
	}
	dst[4] = '\0';
}

static int s10_ois_read_versions(struct s10_ois_mcu *mcu)
{
	u8 hw[4], fw[4];
	int ret;

	ret = s10_ois_read(mcu, OIS_REG_HWVER, hw, sizeof(hw));
	if (ret)
		return ret;
	ret = s10_ois_read(mcu, OIS_REG_VDRINFO, fw, sizeof(fw));
	if (ret)
		return ret;

	s10_ois_sanitize_tag(mcu->hw_ver, hw, true);
	s10_ois_sanitize_tag(mcu->fw_ver, fw, false);
	return 0;
}

static ssize_t fw_version_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);

	return sysfs_emit(buf, "hw=%s fw=%s\n", mcu->hw_ver, mcu->fw_ver);
}
static DEVICE_ATTR_RO(fw_version);

static ssize_t ois_select_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 sel;

	mutex_lock(&mcu->lock);
	sel = mcu->ois_select;
	mutex_unlock(&mcu->lock);

	return sysfs_emit(buf, "%u\n", sel);
}

static ssize_t ois_select_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 val;
	int ret;

	ret = kstrtou8(buf, 0, &val);
	if (ret)
		return ret;
	if (val < OIS_SEL_WIDE || val > OIS_SEL_BOTH)
		return -EINVAL;

	mutex_lock(&mcu->lock);
	mcu->ois_select = val;
	if (mcu->ois_active)
		ret = s10_ois_write8(mcu, OIS_REG_SEL, val);
	mutex_unlock(&mcu->lock);

	return ret ? ret : count;
}
static DEVICE_ATTR_RW(ois_select);

static ssize_t ois_mode_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	const char *name;

	mutex_lock(&mcu->lock);
	name = mcu->mode_idx < 0 ? "off" : s10_ois_modes[mcu->mode_idx].name;
	mutex_unlock(&mcu->lock);

	return sysfs_emit(buf, "%s\n", name);
}

static ssize_t ois_mode_store(struct device *dev,
			      struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	int idx = -1, i, ret = 0;

	if (!sysfs_streq(buf, "off")) {
		for (i = 0; i < ARRAY_SIZE(s10_ois_modes); i++) {
			if (sysfs_streq(buf, s10_ois_modes[i].name)) {
				idx = i;
				break;
			}
		}
		if (idx < 0)
			return -EINVAL;
	}

	mutex_lock(&mcu->lock);
	if (idx < 0) {
		if (mcu->ois_active) {
			ret = s10_ois_write8(mcu, OIS_REG_SERVO_EN, 0x00);
			mcu->ois_active = false;
			mcu->mode_idx = -1;
			pm_runtime_mark_last_busy(dev);
			pm_runtime_put_autosuspend(dev);
		}
		mutex_unlock(&mcu->lock);
		return ret ? ret : count;
	}

	if (!mcu->ois_active) {
		ret = pm_runtime_resume_and_get(dev);
		if (ret < 0) {
			mutex_unlock(&mcu->lock);
			return ret;
		}
		mcu->ois_active = true;
	}

	ret = s10_ois_write8(mcu, OIS_REG_SEL, mcu->ois_select);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_MODE, s10_ois_modes[idx].reg_val);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SERVO_EN, 0x01);
	if (!ret)
		mcu->mode_idx = idx;
	mutex_unlock(&mcu->lock);

	return ret ? ret : count;
}
static DEVICE_ATTR_RW(ois_mode);

static ssize_t aperture_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	const char *str = "unknown";
	u8 val;

	mutex_lock(&mcu->lock);
	val = READ_ONCE(mcu->aperture_val);
	if (val == OIS_APERTURE_F1_5)
		str = "1.5";
	else if (val == OIS_APERTURE_F2_4)
		str = "2.4";
	mutex_unlock(&mcu->lock);

	return sysfs_emit(buf, "%s\n", str);
}

static ssize_t aperture_store(struct device *dev,
			      struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 val;
	int ret;

	if (sysfs_streq(buf, "1.5") || sysfs_streq(buf, "f1.5"))
		val = OIS_APERTURE_F1_5;
	else if (sysfs_streq(buf, "2.4") || sysfs_streq(buf, "f2.4"))
		val = OIS_APERTURE_F2_4;
	else
		return -EINVAL;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;

	mutex_lock(&mcu->lock);
	ret = s10_ois_set_aperture_hw(mcu, val);
	mutex_unlock(&mcu->lock);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	return ret ? ret : count;
}
static DEVICE_ATTR_RW(aperture);

static ssize_t aperture_hall_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 raw[2];
	int ret;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;

	mutex_lock(&mcu->lock);
	ret = s10_ois_poll_zero(mcu, OIS_REG_APERTURE_CMD, 10, 5);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_APERTURE_CMD,
				     OIS_APERTURE_CMD_HALL);
	if (!ret)
		ret = s10_ois_poll_zero(mcu, OIS_REG_APERTURE_CMD, 5, 10);
	if (!ret)
		ret = s10_ois_read(mcu, OIS_REG_APERTURE_HALL, raw, sizeof(raw));
	mutex_unlock(&mcu->lock);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	if (ret)
		return ret;
	return sysfs_emit(buf, "0x%04x\n", get_unaligned_le16(raw));
}
static DEVICE_ATTR_RO(aperture_hall);

static ssize_t gyro_selftest_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 status = 0, raw_x[2], raw_y[2];
	int ret;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;

	mutex_lock(&mcu->lock);
	ret = s10_ois_write8(mcu, OIS_REG_GYRO_ST_TRIG, 0x08);
	if (!ret)
		ret = s10_ois_poll_zero(mcu, OIS_REG_GYRO_ST_TRIG, 20, 30);
	if (!ret)
		ret = s10_ois_read(mcu, OIS_REG_GYRO_ST_STATUS, &status, 1);
	if (!ret)
		ret = s10_ois_read(mcu, OIS_REG_GYRO_ST_X, raw_x, sizeof(raw_x));
	if (!ret)
		ret = s10_ois_read(mcu, OIS_REG_GYRO_ST_Y, raw_y, sizeof(raw_y));
	mutex_unlock(&mcu->lock);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	if (ret)
		return ret;
	return sysfs_emit(buf, "status=%u gstlog0=%d gstlog1=%d\n",
			  status, (s16)get_unaligned_le16(raw_x),
			  (s16)get_unaligned_le16(raw_y));
}
static DEVICE_ATTR_RO(gyro_selftest);

static ssize_t ois_sine_test_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct s10_ois_mcu *mcu = dev_get_drvdata(dev);
	u8 result = 0, raw[8];
	int ret;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;

	mutex_lock(&mcu->lock);
	ret = s10_ois_write8(mcu, OIS_REG_SEL, mcu->ois_select);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_THRESH_WIDE, 50);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_THRESH_TELE, 50);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_ERR_CNT, 0);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_FREQ, 5);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_AMP, 0x2a);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_PULSE, 3);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_CYCLE, 2);
	if (!ret)
		ret = s10_ois_write8(mcu, OIS_REG_SINE_TRIG, 1);
	if (!ret)
		ret = s10_ois_poll_zero(mcu, OIS_REG_SINE_TRIG, 100, 12);
	if (!ret)
		ret = s10_ois_read(mcu, OIS_REG_SINE_RESULT, &result, 1);
	if (!ret)
		ret = s10_ois_read(mcu, OIS_REG_SINE_X_CNT, raw, sizeof(raw));
	mutex_unlock(&mcu->lock);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	if (ret)
		return ret;
	return sysfs_emit(buf, "result=0x%02x sinx=%d siny=%d sinx_cnt=%d siny_cnt=%d\n",
			  result,
			  (s16)get_unaligned_le16(&raw[4]),
			  (s16)get_unaligned_le16(&raw[6]),
			  (s16)get_unaligned_le16(&raw[0]),
			  (s16)get_unaligned_le16(&raw[2]));
}
static DEVICE_ATTR_RO(ois_sine_test);

static struct attribute *s10_ois_attrs[] = {
	&dev_attr_fw_version.attr,
	&dev_attr_ois_select.attr,
	&dev_attr_ois_mode.attr,
	&dev_attr_aperture.attr,
	&dev_attr_aperture_hall.attr,
	&dev_attr_gyro_selftest.attr,
	&dev_attr_ois_sine_test.attr,
	NULL,
};
ATTRIBUTE_GROUPS(s10_ois);

static int s10_ois_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct s10_ois_mcu *mcu;
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENODEV;

	mcu = devm_kzalloc(dev, sizeof(*mcu), GFP_KERNEL);
	if (!mcu)
		return -ENOMEM;

	mcu->client = client;
	mcu->ois_select = OIS_SEL_BOTH;
	mcu->mode_idx = -1;
	mutex_init(&mcu->lock);
	i2c_set_clientdata(client, mcu);

	mcu->vddd = devm_regulator_get(dev, "vddd");
	if (IS_ERR(mcu->vddd))
		return dev_err_probe(dev, PTR_ERR(mcu->vddd), "vddd supply\n");

	mcu->vm = devm_regulator_get(dev, "vm");
	if (IS_ERR(mcu->vm))
		return dev_err_probe(dev, PTR_ERR(mcu->vm), "vm supply\n");

	mcu->vddio = devm_regulator_get_optional(dev, "vddio");
	if (IS_ERR(mcu->vddio)) {
		if (PTR_ERR(mcu->vddio) != -ENODEV)
			return dev_err_probe(dev, PTR_ERR(mcu->vddio), "vddio supply\n");
		mcu->vddio = NULL;
	}

	mcu->vddaf = devm_regulator_get_optional(dev, "vddaf");
	if (IS_ERR(mcu->vddaf)) {
		if (PTR_ERR(mcu->vddaf) != -ENODEV)
			return dev_err_probe(dev, PTR_ERR(mcu->vddaf), "vddaf supply\n");
		mcu->vddaf = NULL;
	}

	mcu->boot0_gpio = devm_gpiod_get_optional(dev, "boot0", GPIOD_OUT_LOW);
	if (IS_ERR(mcu->boot0_gpio))
		return dev_err_probe(dev, PTR_ERR(mcu->boot0_gpio), "boot0 gpio\n");

	mcu->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(mcu->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(mcu->reset_gpio), "reset gpio\n");

	mcu->bus_pins = s10_cam_bus_pins_get(dev, client->adapter);
	if (IS_ERR(mcu->bus_pins))
		return dev_err_probe(dev, PTR_ERR(mcu->bus_pins), "bus pinctrl\n");

	ret = s10_ois_power_on(dev);
	if (ret)
		return dev_err_probe(dev, ret, "power-on failed\n");

	ret = s10_ois_read_versions(mcu);
	if (ret) {
		s10_ois_power_off(dev);
		return dev_err_probe(dev, ret, "MCU version read failed\n");
	}

	/* Default rear main camera to f/1.5 wide-open instead of f/2.4. */
	ret = s10_ois_set_aperture_hw(mcu, OIS_APERTURE_F1_5);
	if (ret)
		dev_warn(dev, "default f/1.5 aperture init failed: %d\n", ret);

	pm_runtime_set_active(dev);
	pm_runtime_get_noresume(dev);
	pm_runtime_enable(dev);
	pm_runtime_set_autosuspend_delay(dev, OIS_AUTOSUSPEND_MS);
	pm_runtime_use_autosuspend(dev);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	dev_info(dev, "OIS MCU ready (hw=%s fw=%s)\n", mcu->hw_ver, mcu->fw_ver);
	return 0;
}

static void s10_ois_remove(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct s10_ois_mcu *mcu = i2c_get_clientdata(client);

	mutex_lock(&mcu->lock);
	if (mcu->ois_active) {
		s10_ois_write8(mcu, OIS_REG_SERVO_EN, 0x00);
		mcu->ois_active = false;
		mcu->mode_idx = -1;
		pm_runtime_put_noidle(dev);
	}
	mutex_unlock(&mcu->lock);

	pm_runtime_disable(dev);
	if (!pm_runtime_status_suspended(dev))
		s10_ois_power_off(dev);
	pm_runtime_set_suspended(dev);
}

static const struct of_device_id s10_ois_of_match[] = {
	{ .compatible = "samsung,s10-ois-mcu" },
	{ }
};
MODULE_DEVICE_TABLE(of, s10_ois_of_match);

static const struct dev_pm_ops s10_ois_pm_ops = {
	SET_RUNTIME_PM_OPS(s10_ois_power_off, s10_ois_power_on, NULL)
};

static struct i2c_driver s10_ois_driver = {
	.driver = {
		.name = "s10-ois-mcu",
		.of_match_table = s10_ois_of_match,
		.pm = &s10_ois_pm_ops,
		.dev_groups = s10_ois_groups,
	},
	.probe = s10_ois_probe,
	.remove = s10_ois_remove,
};
module_i2c_driver(s10_ois_driver);

MODULE_SOFTDEP("pre: s10-s2mpb02 s10-s2mpb03");
MODULE_DESCRIPTION("Galaxy S10 STM32 OIS & variable aperture MCU driver");
MODULE_LICENSE("GPL");
