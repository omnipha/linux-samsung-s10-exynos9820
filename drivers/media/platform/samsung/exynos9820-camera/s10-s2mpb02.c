// SPDX-License-Identifier: GPL-2.0-only
/*
 * Galaxy S10 S2MPB02 camera sub-PMIC regulators (0x59 on USI10).
 *
 * Register layout and voltage ranges follow Samsung Electronics' GPL
 * s2mpb02-regulator.c / s2mpb02-regulator.h (2014).
 *
 * Samsung's DT marks S2MPB02_BUCK1 as 1.3 V, always-on and boot-on. The
 * state observed on this unit before the driver binds is B1CTRL1=0x58 and
 * B1CTRL2=0xc0 (selector 1.6 V). BUCK1 is initialized to 1.3 V and kept
 * enabled for the rear main S2MPB03 supply path.
 *
 * Any secondary camera/grip rails (BUCK2 and LDOs) declared under the DT
 * regulators child node are registered as Linux regulators. Rails that are
 * inactive at boot have their initial register values snapshotted and restored
 * on unload and shutdown; rails already active at boot (for instance after an
 * unclean reset) are still registered so consumers can bind, without forcing
 * them back on at teardown. Undeclared secondary registers are left untouched.
 */
#include <linux/bitmap.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/i2c.h>
#include <linux/led-class-flash.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include "s10-s2mpb02.h"

#define PB02_REG_ID		0x00
#define PB02_REG_B1CTRL1	0x0b
#define PB02_REG_B1CTRL2	0x0c
#define PB02_REG_B2CTRL1	0x0d
#define PB02_REG_B2CTRL2	0x0e
#define PB02_REG_FLED_CTRL1	0x12
#define PB02_REG_FLED_CUR1	0x14
#define PB02_REG_FLED_TIME1	0x15
#define PB02_REG_BST_CTRL2	0x1d
#define PB02_REG_LCTRL(n)	(0x1d + (n))
#define PB02_MAX_REG		0x32

#define PB02_FLED_MODE_MASK	0xc0
#define PB02_FLED_TORCH_ON	0xc0
#define PB02_FLED_FLASH_ON	0x80
#define PB02_FLED_LV_MASK	0x08
#define PB02_FLED_FLASH_CUR_MIN_UA	50000
#define PB02_FLED_FLASH_CUR_STEP_UA	100000
#define PB02_FLED_FLASH_CUR_MAX_UA	1250000
#define PB02_FLED_FLASH_CUR_DEF_UA	1250000
#define PB02_FLED_FLASH_TIME_MIN_US	62500
#define PB02_FLED_FLASH_TIME_STEP_US	62500
#define PB02_FLED_FLASH_TIME_MAX_US	1000000
#define PB02_FLED_FLASH_TIME_DEF_US	500000
#define PB02_FLED_TORCH_TIME	0x0f	/* 16 s */

#define PB02_BUCK1_MIN_UV	400000
#define PB02_BUCK1_STEP_UV	6250
#define PB02_BUCK1_N_VOLTAGES	256
#define PB02_BUCK1_VSEL_MASK	0xff
#define PB02_BUCK1_ENABLE_MASK	0xc0
#define PB02_BUCK1_ENABLE_VAL	0xc0
#define PB02_LDO_ENABLE_MASK	0x80

#define PB02_BOOT_B1CTRL1	0x58
#define PB02_BOOT_B1CTRL2	0xc0
#define PB02_LIVE_B1CTRL1	0xd8
#define PB02_LIVE_B1CTRL2	0x90

struct pb02_saved_reg {
	unsigned int reg;
	unsigned int val;
};

static const struct regulator_ops pb02_buck1_ops = {
	.list_voltage = regulator_list_voltage_linear,
	.map_voltage = regulator_map_voltage_linear,
	.get_voltage_sel = regulator_get_voltage_sel_regmap,
	.set_voltage_sel = regulator_set_voltage_sel_regmap,
	.is_enabled = regulator_is_enabled_regmap,
	.enable = regulator_enable_regmap,
};

static const struct regulator_ops pb02_secondary_ops = {
	.list_voltage = regulator_list_voltage_linear,
	.map_voltage = regulator_map_voltage_linear,
	.get_voltage_sel = regulator_get_voltage_sel_regmap,
	.set_voltage_sel = regulator_set_voltage_sel_regmap,
	.is_enabled = regulator_is_enabled_regmap,
	.enable = regulator_enable_regmap,
	.disable = regulator_disable_regmap,
};

static const struct regulator_desc pb02_buck1_desc = {
	.name = "s2mpb02-buck1",
	.of_match = "s2mpb02-buck1",
	.regulators_node = "regulators",
	.id = 0,
	.ops = &pb02_buck1_ops,
	.type = REGULATOR_VOLTAGE,
	.owner = THIS_MODULE,
	.min_uV = PB02_BUCK1_MIN_UV,
	.uV_step = PB02_BUCK1_STEP_UV,
	.n_voltages = PB02_BUCK1_N_VOLTAGES,
	.vsel_reg = PB02_REG_B1CTRL2,
	.vsel_mask = PB02_BUCK1_VSEL_MASK,
	.enable_reg = PB02_REG_B1CTRL1,
	.enable_mask = PB02_BUCK1_ENABLE_MASK,
	.enable_val = PB02_BUCK1_ENABLE_VAL,
	.enable_time = 100,
};

/* LDO1..5 step 12.5 mV, LDO6..18 step 25 mV, both from 0.6 V. */
#define PB02_LDO(_n, _step) { \
	.name = "s2mpb02-ldo" #_n, \
	.of_match = "s2mpb02-ldo" #_n, \
	.regulators_node = "regulators", \
	.id = _n, \
	.ops = &pb02_secondary_ops, \
	.type = REGULATOR_VOLTAGE, \
	.owner = THIS_MODULE, \
	.min_uV = 600000, \
	.uV_step = _step, \
	.n_voltages = 128, \
	.vsel_reg = PB02_REG_LCTRL(_n), \
	.vsel_mask = 0x7f, \
	.enable_reg = PB02_REG_LCTRL(_n), \
	.enable_mask = PB02_LDO_ENABLE_MASK, \
	.enable_time = 180, \
}

/* BUCK2 first so reverse-order restore disables LDOs before BUCK2. */
static const struct regulator_desc pb02_secondary_desc[] = {
	{
		.name = "s2mpb02-buck2",
		.of_match = "s2mpb02-buck2",
		.regulators_node = "regulators",
		.id = 2,
		.ops = &pb02_secondary_ops,
		.type = REGULATOR_VOLTAGE,
		.owner = THIS_MODULE,
		.min_uV = PB02_BUCK1_MIN_UV,
		.uV_step = PB02_BUCK1_STEP_UV,
		.n_voltages = PB02_BUCK1_N_VOLTAGES,
		.vsel_reg = PB02_REG_B2CTRL2,
		.vsel_mask = PB02_BUCK1_VSEL_MASK,
		.enable_reg = PB02_REG_B2CTRL1,
		.enable_mask = PB02_BUCK1_ENABLE_MASK,
		.enable_val = PB02_BUCK1_ENABLE_VAL,
		.enable_time = 100,
	},
	PB02_LDO(3, 12500),
	PB02_LDO(4, 12500),
	PB02_LDO(5, 12500),
	PB02_LDO(6, 25000),
	PB02_LDO(7, 25000),
	PB02_LDO(8, 25000),
	PB02_LDO(10, 25000),
	PB02_LDO(11, 25000),
	PB02_LDO(12, 25000),
	PB02_LDO(13, 25000),
	PB02_LDO(14, 25000),
	PB02_LDO(15, 25000),
	PB02_LDO(16, 25000),
	PB02_LDO(17, 25000),
};

struct pb02 {
	struct regmap *map;
	struct mutex fled_lock;
	struct led_classdev torch;
	struct led_classdev_flash strobe;
	u8 flash_cur_sel;
	u8 flash_time_sel;
	unsigned int fled_ctrl1_init;
	unsigned int fled_cur1_init;
	unsigned int fled_time1_init;
	bool fled_initialized;
	DECLARE_BITMAP(writable, PB02_MAX_REG + 1);
	struct pb02_saved_reg saved[ARRAY_SIZE(pb02_secondary_desc) + 1];
	unsigned int num_saved;
};

static bool pb02_writable(struct device *dev, unsigned int reg)
{
	struct pb02 *pb02 = dev_get_drvdata(dev);

	if (reg == PB02_REG_B1CTRL1 || reg == PB02_REG_B1CTRL2)
		return true;
	if (!pb02 || reg > PB02_MAX_REG)
		return false;
	return test_bit(reg, pb02->writable);
}

static const struct regmap_config pb02_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = PB02_MAX_REG,
	.cache_type = REGCACHE_NONE,
	.writeable_reg = pb02_writable,
};

static DEFINE_MUTEX(pb02_lock);
static struct device *pb02_ready_dev;

static void pb02_unready(void *unused)
{
	mutex_lock(&pb02_lock);
	pb02_ready_dev = NULL;
	mutex_unlock(&pb02_lock);
}

int s10_s2mpb02_buck1_require(struct device *consumer)
{
	struct device_link *link;
	struct device *supplier;

	mutex_lock(&pb02_lock);
	supplier = pb02_ready_dev;
	if (supplier)
		get_device(supplier);
	mutex_unlock(&pb02_lock);
	if (!supplier)
		return -EPROBE_DEFER;

	link = device_link_add(consumer, supplier, DL_FLAG_AUTOREMOVE_CONSUMER);
	put_device(supplier);
	return link ? 0 : -ENOMEM;
}
EXPORT_SYMBOL_GPL(s10_s2mpb02_buck1_require);

static void pb02_restore_secondary(void *data)
{
	struct pb02 *pb02 = data;
	unsigned int i;
	int ret;

	/* Reverse order: LDOs first, then BUCK2 disable, then BUCK2 vsel. */
	for (i = pb02->num_saved; i-- > 0; ) {
		ret = regmap_write(pb02->map, pb02->saved[i].reg,
				   pb02->saved[i].val);
		if (ret)
			pr_err("s10-s2mpb02: restore reg %#x failed: %d\n",
			       pb02->saved[i].reg, ret);
	}
}

static const u8 pb02_torch_table[] = { 2, 4, 4, 5, 6, 8, 9, 10, 10, 12 };

static int pb02_torch_set(struct led_classdev *led, enum led_brightness value)
{
	struct pb02 *pb02 = container_of(led, struct pb02, torch);
	unsigned int idx;
	int ret;

	mutex_lock(&pb02->fled_lock);
	if (value == LED_OFF) {
		ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CTRL1,
					 PB02_FLED_MODE_MASK, 0);
		mutex_unlock(&pb02->fled_lock);
		return ret;
	}

	idx = min_t(unsigned int, value, ARRAY_SIZE(pb02_torch_table)) - 1;
	ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CUR1,
				 0x0f, pb02_torch_table[idx]);
	if (!ret)
		ret = regmap_update_bits(pb02->map, PB02_REG_FLED_TIME1,
					 0x0f, PB02_FLED_TORCH_TIME);
	if (!ret)
		ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CTRL1,
					 PB02_FLED_MODE_MASK | PB02_FLED_LV_MASK,
					 PB02_FLED_TORCH_ON);
	mutex_unlock(&pb02->fled_lock);
	return ret;
}

static u8 pb02_flash_cur_to_sel(u32 ua)
{
	u32 clamped = clamp_t(u32, ua, PB02_FLED_FLASH_CUR_MIN_UA,
			      PB02_FLED_FLASH_CUR_MAX_UA);

	return (clamped - PB02_FLED_FLASH_CUR_MIN_UA) /
	       PB02_FLED_FLASH_CUR_STEP_UA;
}

static u8 pb02_flash_time_to_sel(u32 us)
{
	u32 clamped = clamp_t(u32, us, PB02_FLED_FLASH_TIME_MIN_US,
			      PB02_FLED_FLASH_TIME_MAX_US);

	return (clamped - PB02_FLED_FLASH_TIME_MIN_US) /
	       PB02_FLED_FLASH_TIME_STEP_US;
}

static int pb02_fled_set_strobe(struct pb02 *pb02, bool state)
{
	int ret;

	mutex_lock(&pb02->fled_lock);
	ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CTRL1,
				 PB02_FLED_MODE_MASK, 0);
	if (ret || !state) {
		mutex_unlock(&pb02->fled_lock);
		return ret;
	}

	ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CUR1,
				 0xf0, pb02->flash_cur_sel << 4);
	if (!ret)
		ret = regmap_update_bits(pb02->map, PB02_REG_FLED_TIME1,
					 0xf0, pb02->flash_time_sel << 4);
	if (!ret)
		ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CTRL1,
					 PB02_FLED_MODE_MASK | PB02_FLED_LV_MASK,
					 PB02_FLED_FLASH_ON);
	mutex_unlock(&pb02->fled_lock);
	return ret;
}

static int pb02_strobe_brightness_set(struct led_classdev *led,
				      enum led_brightness value)
{
	struct led_classdev_flash *fled_cdev = lcdev_to_flcdev(led);
	struct pb02 *pb02 = container_of(fled_cdev, struct pb02, strobe);

	return pb02_fled_set_strobe(pb02, value != LED_OFF);
}

static int pb02_flash_strobe_set(struct led_classdev_flash *fled_cdev,
				 bool state)
{
	struct pb02 *pb02 = container_of(fled_cdev, struct pb02, strobe);

	return pb02_fled_set_strobe(pb02, state);
}

static int pb02_flash_strobe_get(struct led_classdev_flash *fled_cdev,
				 bool *state)
{
	struct pb02 *pb02 = container_of(fled_cdev, struct pb02, strobe);
	unsigned int val;
	int ret;

	mutex_lock(&pb02->fled_lock);
	ret = regmap_read(pb02->map, PB02_REG_FLED_CTRL1, &val);
	mutex_unlock(&pb02->fled_lock);
	if (ret)
		return ret;

	*state = (val & PB02_FLED_MODE_MASK) == PB02_FLED_FLASH_ON;
	return 0;
}

static int pb02_flash_brightness_set(struct led_classdev_flash *fled_cdev,
				     u32 brightness)
{
	struct pb02 *pb02 = container_of(fled_cdev, struct pb02, strobe);
	u8 sel = pb02_flash_cur_to_sel(brightness);
	int ret;

	mutex_lock(&pb02->fled_lock);
	pb02->flash_cur_sel = sel;
	ret = regmap_update_bits(pb02->map, PB02_REG_FLED_CUR1, 0xf0, sel << 4);
	mutex_unlock(&pb02->fled_lock);
	return ret;
}

static int pb02_flash_timeout_set(struct led_classdev_flash *fled_cdev,
				   u32 timeout)
{
	struct pb02 *pb02 = container_of(fled_cdev, struct pb02, strobe);
	u8 sel = pb02_flash_time_to_sel(timeout);
	int ret;

	mutex_lock(&pb02->fled_lock);
	pb02->flash_time_sel = sel;
	ret = regmap_update_bits(pb02->map, PB02_REG_FLED_TIME1, 0xf0, sel << 4);
	mutex_unlock(&pb02->fled_lock);
	return ret;
}

static const struct led_flash_ops pb02_flash_ops = {
	.flash_brightness_set = pb02_flash_brightness_set,
	.strobe_set = pb02_flash_strobe_set,
	.strobe_get = pb02_flash_strobe_get,
	.timeout_set = pb02_flash_timeout_set,
};

static void pb02_restore_fled(void *data)
{
	struct pb02 *pb02 = data;
	int ret;

	mutex_lock(&pb02->fled_lock);
	regmap_update_bits(pb02->map, PB02_REG_FLED_CTRL1,
			   PB02_FLED_MODE_MASK, 0);
	ret = regmap_write(pb02->map, PB02_REG_FLED_CUR1, pb02->fled_cur1_init);
	ret |= regmap_write(pb02->map, PB02_REG_FLED_TIME1, pb02->fled_time1_init);
	ret |= regmap_write(pb02->map, PB02_REG_FLED_CTRL1, pb02->fled_ctrl1_init);
	if (ret)
		pr_err("s10-s2mpb02: restore FLED registers failed: %d\n", ret);
	mutex_unlock(&pb02->fled_lock);
}

static int pb02_leds_init(struct device *dev, struct pb02 *pb02)
{
	int ret;

	mutex_init(&pb02->fled_lock);
	ret = regmap_read(pb02->map, PB02_REG_FLED_CTRL1, &pb02->fled_ctrl1_init);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_FLED_CUR1, &pb02->fled_cur1_init);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_FLED_TIME1, &pb02->fled_time1_init);
	if (ret)
		return dev_err_probe(dev, ret, "failed to read FLED boot state\n");

	set_bit(PB02_REG_FLED_CTRL1, pb02->writable);
	set_bit(PB02_REG_FLED_CUR1, pb02->writable);
	set_bit(PB02_REG_FLED_TIME1, pb02->writable);
	pb02->fled_initialized = true;

	/* Register restore before LEDs so LIFO teardown unregisters sysfs first. */
	ret = devm_add_action_or_reset(dev, pb02_restore_fled, pb02);
	if (ret)
		return ret;

	pb02->torch.name = "white:torch";
	pb02->torch.max_brightness = ARRAY_SIZE(pb02_torch_table);
	pb02->torch.brightness_set_blocking = pb02_torch_set;

	pb02->flash_cur_sel = pb02_flash_cur_to_sel(PB02_FLED_FLASH_CUR_DEF_UA);
	pb02->flash_time_sel = pb02_flash_time_to_sel(PB02_FLED_FLASH_TIME_DEF_US);
	pb02->strobe.led_cdev.name = "s2mpb02:strobe";
	pb02->strobe.led_cdev.max_brightness = 1;
	pb02->strobe.led_cdev.flags = LED_DEV_CAP_FLASH;
	pb02->strobe.led_cdev.brightness_set_blocking = pb02_strobe_brightness_set;
	pb02->strobe.ops = &pb02_flash_ops;
	pb02->strobe.brightness.min = PB02_FLED_FLASH_CUR_MIN_UA;
	pb02->strobe.brightness.max = PB02_FLED_FLASH_CUR_MAX_UA;
	pb02->strobe.brightness.step = PB02_FLED_FLASH_CUR_STEP_UA;
	pb02->strobe.brightness.val = PB02_FLED_FLASH_CUR_DEF_UA;
	pb02->strobe.timeout.min = PB02_FLED_FLASH_TIME_MIN_US;
	pb02->strobe.timeout.max = PB02_FLED_FLASH_TIME_MAX_US;
	pb02->strobe.timeout.step = PB02_FLED_FLASH_TIME_STEP_US;
	pb02->strobe.timeout.val = PB02_FLED_FLASH_TIME_DEF_US;

	ret = devm_led_classdev_register(dev, &pb02->torch);
	if (ret)
		return dev_err_probe(dev, ret, "failed to register torch LED\n");
	ret = devm_led_classdev_flash_register(dev, &pb02->strobe);
	if (ret)
		return dev_err_probe(dev, ret, "failed to register strobe flash LED\n");

	dev_info(dev, "FLED initialized (boot ctrl1=%#04x cur1=%#04x time1=%#04x)\n",
		 pb02->fled_ctrl1_init, pb02->fled_cur1_init, pb02->fled_time1_init);
	return 0;
}

static void pb02_shutdown(struct i2c_client *client)
{
	struct pb02 *pb02 = dev_get_drvdata(&client->dev);

	if (pb02 && pb02->fled_initialized)
		pb02_restore_fled(pb02);
	if (pb02 && pb02->num_saved)
		pb02_restore_secondary(pb02);
}

static int pb02_register_secondary(struct device *dev, struct pb02 *pb02)
{
	struct regulator_config config = { .dev = dev, .regmap = pb02->map };
	struct device_node *regulators_np, *child;
	struct regulator_dev *rdev;
	unsigned int i, en_val, vsel_val, en_match;
	int ret;

	regulators_np = of_get_child_by_name(dev->of_node, "regulators");
	if (!regulators_np)
		return 0;

	/* Register restore before regulators so LIFO teardown unregisters first. */
	ret = devm_add_action_or_reset(dev, pb02_restore_secondary, pb02);
	if (ret) {
		of_node_put(regulators_np);
		return ret;
	}

	for (i = 0; i < ARRAY_SIZE(pb02_secondary_desc); i++) {
		const struct regulator_desc *desc = &pb02_secondary_desc[i];
		bool boot_active;

		child = of_get_child_by_name(regulators_np, desc->of_match);
		if (!child)
			continue;
		of_node_put(child);

		ret = regmap_read(pb02->map, desc->enable_reg, &en_val);
		if (ret) {
			of_node_put(regulators_np);
			return dev_err_probe(dev, ret,
					     "failed to read %s enable reg %#x\n",
					     desc->name, desc->enable_reg);
		}
		en_match = desc->enable_val ? desc->enable_val : desc->enable_mask;
		boot_active = (en_val & desc->enable_mask) == en_match;
		if (boot_active)
			dev_info(dev, "%s already active at boot (%#04x); registering without teardown restore\n",
				 desc->name, en_val);

		if (desc->vsel_reg != desc->enable_reg) {
			ret = regmap_read(pb02->map, desc->vsel_reg, &vsel_val);
			if (ret) {
				of_node_put(regulators_np);
				return dev_err_probe(dev, ret,
						     "failed to read %s vsel reg %#x\n",
						     desc->name, desc->vsel_reg);
			}
			if (!boot_active) {
				pb02->saved[pb02->num_saved].reg = desc->vsel_reg;
				pb02->saved[pb02->num_saved].val = vsel_val;
				pb02->num_saved++;
			}
			set_bit(desc->vsel_reg, pb02->writable);
		}

		if (!boot_active) {
			pb02->saved[pb02->num_saved].reg = desc->enable_reg;
			pb02->saved[pb02->num_saved].val = en_val;
			pb02->num_saved++;
		}
		set_bit(desc->enable_reg, pb02->writable);

		rdev = devm_regulator_register(dev, desc, &config);
		if (IS_ERR(rdev)) {
			of_node_put(regulators_np);
			return dev_err_probe(dev, PTR_ERR(rdev),
					     "failed to register %s\n",
					     desc->name);
		}
		dev_info(dev, "%s registered (boot %#04x)\n", desc->name, en_val);
	}

	of_node_put(regulators_np);
	return 0;
}

static int pb02_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct regulator_config config = { .dev = dev };
	struct regulator_dev *rdev;
	struct pb02 *pb02;
	unsigned int id, bst2, c1, c2;
	int ret;

	if (client->addr != 0x59 ||
	    (!of_machine_is_compatible("samsung,beyond1lte") &&
	     !of_machine_is_compatible("samsung,beyond2lte")))
		return -ENODEV;

	pb02 = devm_kzalloc(dev, sizeof(*pb02), GFP_KERNEL);
	if (!pb02)
		return -ENOMEM;

	dev_set_drvdata(dev, pb02);
	pb02->map = devm_regmap_init_i2c(client, &pb02_regmap_config);
	if (IS_ERR(pb02->map))
		return PTR_ERR(pb02->map);

	ret = regmap_read(pb02->map, PB02_REG_ID, &id);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_BST_CTRL2, &bst2);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_B1CTRL1, &c1);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_B1CTRL2, &c2);
	if (ret)
		return dev_err_probe(dev, ret, "S2MPB02 read failed\n");

	dev_info(dev, "S2MPB02 ID=%#04x BST2=%#04x B1CTRL1=%#04x B1CTRL2=%#04x\n",
		 id, bst2, c1, c2);

	if (id != 0x00 || bst2 != 0x90)
		return dev_err_probe(dev, -ENODEV,
				     "unexpected chip ID/BST2: %#04x/%#04x\n",
				     id, bst2);

	if (c1 == PB02_BOOT_B1CTRL1 && c2 == PB02_BOOT_B1CTRL2) {
		ret = regmap_write(pb02->map, PB02_REG_B1CTRL2, PB02_LIVE_B1CTRL2);
		if (ret)
			return dev_err_probe(dev, ret, "BUCK1 voltage write failed\n");
		usleep_range(2000, 2500);
		ret = regmap_read(pb02->map, PB02_REG_B1CTRL2, &c2);
		if (ret || c2 != PB02_LIVE_B1CTRL2) {
			dev_err(dev, "BUCK1 voltage readback failed: %#04x\n", c2);
			return dev_err_probe(dev, ret ?: -EIO,
					     "BUCK1 voltage not confirmed\n");
		}
		ret = regmap_update_bits(pb02->map, PB02_REG_B1CTRL1,
					 PB02_BUCK1_ENABLE_MASK, PB02_BUCK1_ENABLE_VAL);
		if (ret)
			return dev_err_probe(dev, ret, "BUCK1 enable update failed\n");
		usleep_range(5000, 6000);
	} else if (c1 == PB02_BOOT_B1CTRL1 && c2 == PB02_LIVE_B1CTRL2) {
		ret = regmap_update_bits(pb02->map, PB02_REG_B1CTRL1,
					 PB02_BUCK1_ENABLE_MASK, PB02_BUCK1_ENABLE_VAL);
		if (ret)
			return dev_err_probe(dev, ret, "BUCK1 enable update failed\n");
		usleep_range(5000, 6000);
	} else if ((c1 & PB02_BUCK1_ENABLE_MASK) == PB02_BUCK1_ENABLE_VAL &&
		   c2 == PB02_LIVE_B1CTRL2) {
		dev_info(dev, "BUCK1 already active (%#04x/%#04x)\n", c1, c2);
	} else if ((c1 & PB02_BUCK1_ENABLE_MASK) == PB02_BUCK1_ENABLE_VAL &&
		   c2 == PB02_BOOT_B1CTRL2) {
		ret = regmap_write(pb02->map, PB02_REG_B1CTRL2, PB02_LIVE_B1CTRL2);
		if (ret)
			return dev_err_probe(dev, ret, "BUCK1 voltage write failed\n");
		usleep_range(25000, 26000);
	} else {
		return dev_err_probe(dev, -ENODEV,
				     "unsupported BUCK1 state: %#04x/%#04x\n",
				     c1, c2);
	}

	ret = regmap_read(pb02->map, PB02_REG_B1CTRL1, &c1);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_B1CTRL2, &c2);
	if (ret || (c1 & PB02_BUCK1_ENABLE_MASK) != PB02_BUCK1_ENABLE_VAL ||
	    c2 != PB02_LIVE_B1CTRL2)
		return dev_err_probe(dev, ret ?: -EIO,
				     "BUCK1 final state invalid: %#04x/%#04x\n",
				     c1, c2);
	dev_info(dev, "BUCK1 confirmed at 1.3 V selector (%#04x/%#04x)\n", c1, c2);

	config.regmap = pb02->map;
	rdev = devm_regulator_register(dev, &pb02_buck1_desc, &config);
	if (IS_ERR(rdev))
		return dev_err_probe(dev, PTR_ERR(rdev),
				     "failed to register BUCK1\n");

	ret = regmap_read(pb02->map, PB02_REG_B1CTRL1, &c1);
	ret = ret ?: regmap_read(pb02->map, PB02_REG_B1CTRL2, &c2);
	if (ret || (c1 & PB02_BUCK1_ENABLE_MASK) != PB02_BUCK1_ENABLE_VAL ||
	    c2 != PB02_LIVE_B1CTRL2)
		return dev_err_probe(dev, ret ?: -EIO,
				     "BUCK1 state changed by regulator core: %#04x/%#04x\n",
				     c1, c2);
	dev_info(dev, "BUCK1 registered, final state %#04x/%#04x\n", c1, c2);

	ret = pb02_register_secondary(dev, pb02);
	if (ret)
		return ret;

	ret = pb02_leds_init(dev, pb02);
	if (ret)
		return ret;

	ret = devm_add_action_or_reset(dev, pb02_unready, NULL);
	if (ret)
		return ret;

	mutex_lock(&pb02_lock);
	pb02_ready_dev = dev;
	mutex_unlock(&pb02_lock);

	return 0;
}

static const struct of_device_id pb02_match[] = {
	{ .compatible = "samsung,s2mpb02-camera-test" },
	{ }
};
MODULE_DEVICE_TABLE(of, pb02_match);

static struct i2c_driver pb02_driver = {
	.driver = {
		.name = "s10-s2mpb02",
		.of_match_table = pb02_match,
	},
	.probe = pb02_probe,
	.shutdown = pb02_shutdown,
};
module_i2c_driver(pb02_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Samsung S2MPB02 camera sub-PMIC regulators and flash LED");
