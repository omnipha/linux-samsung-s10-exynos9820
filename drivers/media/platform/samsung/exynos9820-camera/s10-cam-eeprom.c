// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only camera calibration EEPROM driver for Galaxy S10 (Exynos 9820).
 *
 * Exposes the camera module I2C calibration ROMs (rear main+tele 64 KiB,
 * rear ultra-wide 16 KiB, front 16 KiB) as read-only NVMEM devices while
 * managing camera I/O supplies and shared-bus "camera-on" pinctrl via
 * runtime PM so rails and pins remain off when idle.
 */
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/nvmem-provider.h>
#include <linux/of.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>

#include "s10-cam-bus.h"

#define S10_EEPROM_READ_CHUNK		64
#define S10_EEPROM_POWER_DELAY_US	2000
#define S10_EEPROM_AUTOSUSPEND_MS	200

struct s10_cam_eeprom {
	struct i2c_client *client;
	struct regulator *vddio;
	struct regulator *shared_io;
	struct s10_cam_bus_client *bus_pins;
	struct mutex lock;
	u32 size;
};

static int s10_cam_eeprom_i2c_read(struct s10_cam_eeprom *ee, u16 offset,
				   u8 *buf, size_t len)
{
	u8 addr_buf[2] = { offset >> 8, offset & 0xff };
	struct i2c_msg msgs[] = {
		{
			.addr = ee->client->addr,
			.len = sizeof(addr_buf),
			.buf = addr_buf,
		},
		{
			.addr = ee->client->addr,
			.flags = I2C_M_RD,
			.len = len,
			.buf = buf,
		},
	};
	int attempt, ret = -EIO;

	for (attempt = 0; attempt < 2; attempt++) {
		ret = i2c_transfer(ee->client->adapter, msgs, ARRAY_SIZE(msgs));
		if (ret == ARRAY_SIZE(msgs))
			return 0;
		if (ret >= 0)
			ret = -EIO;
		if (ret != -EAGAIN && ret != -ENXIO && ret != -EREMOTEIO)
			return ret;
		usleep_range(1000, 1500);
	}

	return ret;
}

static int s10_cam_eeprom_power_on(struct device *dev)
{
	struct s10_cam_eeprom *ee = dev_get_drvdata(dev);
	int ret;

	if (ee->shared_io) {
		ret = regulator_enable(ee->shared_io);
		if (ret)
			return ret;
		usleep_range(500, 1000);
	}

	ret = regulator_enable(ee->vddio);
	if (ret)
		goto err_shared_io;
	usleep_range(500, 1000);

	ret = s10_cam_bus_pins_acquire(ee->bus_pins);
	if (ret)
		goto err_vddio;

	usleep_range(S10_EEPROM_POWER_DELAY_US, S10_EEPROM_POWER_DELAY_US + 500);
	return 0;

err_vddio:
	regulator_disable(ee->vddio);
err_shared_io:
	if (ee->shared_io)
		regulator_disable(ee->shared_io);
	return ret;
}

static int s10_cam_eeprom_power_off(struct device *dev)
{
	struct s10_cam_eeprom *ee = dev_get_drvdata(dev);

	s10_cam_bus_pins_release(ee->bus_pins);
	regulator_disable(ee->vddio);
	if (ee->shared_io)
		regulator_disable(ee->shared_io);
	return 0;
}

static int s10_cam_eeprom_reg_read(void *context, unsigned int offset,
				   void *val, size_t bytes)
{
	struct s10_cam_eeprom *ee = context;
	struct device *dev = &ee->client->dev;
	u8 *dst = val;
	size_t done = 0;
	int ret;

	if (offset >= ee->size || bytes > ee->size - offset)
		return -EINVAL;
	if (!bytes)
		return 0;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;

	mutex_lock(&ee->lock);
	while (done < bytes) {
		size_t chunk = min_t(size_t, bytes - done, S10_EEPROM_READ_CHUNK);

		ret = s10_cam_eeprom_i2c_read(ee, offset + done, dst + done, chunk);
		if (ret)
			break;
		done += chunk;
	}
	mutex_unlock(&ee->lock);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);
	return ret;
}

static int s10_cam_eeprom_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct nvmem_config nvmem_cfg = { };
	struct nvmem_device *nvmem;
	struct s10_cam_eeprom *ee;
	const char *label = NULL;
	u8 test_byte;
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENODEV;

	ee = devm_kzalloc(dev, sizeof(*ee), GFP_KERNEL);
	if (!ee)
		return -ENOMEM;

	ee->client = client;
	mutex_init(&ee->lock);
	i2c_set_clientdata(client, ee);

	ret = of_property_read_u32(dev->of_node, "size", &ee->size);
	if (ret || !ee->size || ee->size > SZ_64K)
		return dev_err_probe(dev, ret ? ret : -EINVAL,
				     "invalid or missing EEPROM size\n");

	ee->vddio = devm_regulator_get(dev, "vddio");
	if (IS_ERR(ee->vddio))
		return dev_err_probe(dev, PTR_ERR(ee->vddio), "vddio supply\n");

	ee->shared_io = devm_regulator_get_optional(dev, "shared-io");
	if (IS_ERR(ee->shared_io)) {
		if (PTR_ERR(ee->shared_io) != -ENODEV)
			return dev_err_probe(dev, PTR_ERR(ee->shared_io),
					     "shared-io supply\n");
		ee->shared_io = NULL;
	}

	ee->bus_pins = s10_cam_bus_pins_get(dev, client->adapter);
	if (IS_ERR(ee->bus_pins))
		return dev_err_probe(dev, PTR_ERR(ee->bus_pins), "bus pinctrl\n");

	ret = s10_cam_eeprom_power_on(dev);
	if (ret)
		return dev_err_probe(dev, ret, "power-on failed\n");

	ret = s10_cam_eeprom_i2c_read(ee, 0, &test_byte, 1);
	if (ret) {
		s10_cam_eeprom_power_off(dev);
		return dev_err_probe(dev, ret, "EEPROM probe read failed\n");
	}

	pm_runtime_set_active(dev);
	pm_runtime_get_noresume(dev);
	pm_runtime_enable(dev);
	pm_runtime_set_autosuspend_delay(dev, S10_EEPROM_AUTOSUSPEND_MS);
	pm_runtime_use_autosuspend(dev);

	if (of_property_read_string(dev->of_node, "label", &label) == 0) {
		nvmem_cfg.id = NVMEM_DEVID_NONE;
		nvmem_cfg.name = label;
	} else {
		nvmem_cfg.id = NVMEM_DEVID_AUTO;
		nvmem_cfg.name = dev_name(dev);
	}

	nvmem_cfg.type = NVMEM_TYPE_EEPROM;
	nvmem_cfg.dev = dev;
	nvmem_cfg.read_only = true;
	nvmem_cfg.root_only = true;
	nvmem_cfg.owner = THIS_MODULE;
	nvmem_cfg.compat = true;
	nvmem_cfg.base_dev = dev;
	nvmem_cfg.reg_read = s10_cam_eeprom_reg_read;
	nvmem_cfg.priv = ee;
	nvmem_cfg.stride = 1;
	nvmem_cfg.word_size = 1;
	nvmem_cfg.size = ee->size;

	nvmem = devm_nvmem_register(dev, &nvmem_cfg);
	if (IS_ERR(nvmem)) {
		ret = PTR_ERR(nvmem);
		goto err_pm;
	}

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	dev_info(dev, "camera calibration EEPROM ready (%u bytes)\n", ee->size);
	return 0;

err_pm:
	pm_runtime_disable(dev);
	pm_runtime_put_noidle(dev);
	if (!pm_runtime_status_suspended(dev))
		s10_cam_eeprom_power_off(dev);
	pm_runtime_set_suspended(dev);
	return ret;
}

static void s10_cam_eeprom_remove(struct i2c_client *client)
{
	struct device *dev = &client->dev;

	pm_runtime_disable(dev);
	if (!pm_runtime_status_suspended(dev))
		s10_cam_eeprom_power_off(dev);
	pm_runtime_set_suspended(dev);
}

static const struct of_device_id s10_cam_eeprom_of_match[] = {
	{ .compatible = "samsung,s10-cam-eeprom" },
	{ }
};
MODULE_DEVICE_TABLE(of, s10_cam_eeprom_of_match);

static const struct dev_pm_ops s10_cam_eeprom_pm_ops = {
	SET_RUNTIME_PM_OPS(s10_cam_eeprom_power_off, s10_cam_eeprom_power_on, NULL)
};

static struct i2c_driver s10_cam_eeprom_driver = {
	.driver = {
		.name = "s10-cam-eeprom",
		.of_match_table = s10_cam_eeprom_of_match,
		.pm = &s10_cam_eeprom_pm_ops,
	},
	.probe = s10_cam_eeprom_probe,
	.remove = s10_cam_eeprom_remove,
};
module_i2c_driver(s10_cam_eeprom_driver);

MODULE_SOFTDEP("pre: s10-s2mpb02 s10-s2mpb03");
MODULE_DESCRIPTION("Galaxy S10 read-only camera calibration EEPROM driver");
MODULE_LICENSE("GPL");
