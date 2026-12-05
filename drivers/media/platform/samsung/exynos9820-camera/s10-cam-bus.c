// SPDX-License-Identifier: GPL-2.0-only
/*
 * Shared camera I2C bus pinctrl refcounting for Galaxy S10 (Exynos 9820).
 *
 * Camera I2C adapters on beyond2lte declare "default" (idle input) and
 * "camera-on" (active HSI2C) pin states so lines are not driven while sensor
 * or VCM pull-ups are unpowered. Multiple devices (sensors, VCMs, EEPROMs)
 * share the same adapter, so pin-state transitions are refcounted per adapter.
 */
#include <linux/err.h>
#include <linux/i2c.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pinctrl/consumer.h>
#include <linux/slab.h>

#include "s10-cam-bus.h"

struct s10_cam_bus {
	struct list_head node;
	struct i2c_adapter *adapter;
	struct pinctrl *pins;
	struct pinctrl_state *pins_idle;
	struct pinctrl_state *pins_active;
	unsigned int users;
	unsigned int active_count;
};

struct s10_cam_bus_client {
	struct s10_cam_bus *bus;
	bool active;
};

static LIST_HEAD(cam_bus_list);
static DEFINE_MUTEX(cam_bus_lock);

static void s10_cam_bus_pins_put(void *data)
{
	struct s10_cam_bus_client *client = data;
	struct s10_cam_bus *bus = client->bus;

	mutex_lock(&cam_bus_lock);
	if (client->active) {
		client->active = false;
		if (--bus->active_count == 0)
			pinctrl_select_state(bus->pins, bus->pins_idle);
	}
	if (--bus->users == 0) {
		list_del(&bus->node);
		pinctrl_put(bus->pins);
		kfree(bus);
	}
	mutex_unlock(&cam_bus_lock);
	kfree(client);
}

/**
 * s10_cam_bus_pins_get - acquire a refcounted bus-pinctrl handle for @adap
 * @dev: device owning the managed lifetime of the returned client handle
 * @adap: parent I2C adapter whose "default" and "camera-on" states are used
 *
 * Returns a managed client handle or an ERR_PTR on failure.
 */
struct s10_cam_bus_client *s10_cam_bus_pins_get(struct device *dev,
						struct i2c_adapter *adap)
{
	struct s10_cam_bus_client *client;
	struct s10_cam_bus *bus = NULL, *iter;
	int ret;

	client = kzalloc(sizeof(*client), GFP_KERNEL);
	if (!client)
		return ERR_PTR(-ENOMEM);

	mutex_lock(&cam_bus_lock);
	list_for_each_entry(iter, &cam_bus_list, node) {
		if (iter->adapter == adap) {
			bus = iter;
			break;
		}
	}

	if (!bus) {
		struct pinctrl *pins;
		struct pinctrl_state *idle, *active;

		pins = pinctrl_get(adap->dev.parent);
		if (IS_ERR(pins)) {
			ret = PTR_ERR(pins);
			goto err_unlock;
		}
		idle = pinctrl_lookup_state(pins, "default");
		active = pinctrl_lookup_state(pins, "camera-on");
		if (IS_ERR(idle) || IS_ERR(active)) {
			pinctrl_put(pins);
			ret = -EINVAL;
			dev_err(dev,
				"adapter needs \"default\" and \"camera-on\" pin states\n");
			goto err_unlock;
		}

		bus = kzalloc(sizeof(*bus), GFP_KERNEL);
		if (!bus) {
			pinctrl_put(pins);
			ret = -ENOMEM;
			goto err_unlock;
		}
		bus->adapter = adap;
		bus->pins = pins;
		bus->pins_idle = idle;
		bus->pins_active = active;
		list_add(&bus->node, &cam_bus_list);
	}

	bus->users++;
	client->bus = bus;
	mutex_unlock(&cam_bus_lock);

	ret = devm_add_action_or_reset(dev, s10_cam_bus_pins_put, client);
	if (ret)
		return ERR_PTR(ret);

	return client;

err_unlock:
	mutex_unlock(&cam_bus_lock);
	kfree(client);
	return ERR_PTR(ret);
}
EXPORT_SYMBOL_GPL(s10_cam_bus_pins_get);

/**
 * s10_cam_bus_pins_acquire - select "camera-on" pin state on first user
 * @client: bus-pinctrl handle returned by s10_cam_bus_pins_get()
 *
 * Callers must power bus pull-up supplies before calling this function.
 */
int s10_cam_bus_pins_acquire(struct s10_cam_bus_client *client)
{
	struct s10_cam_bus *bus = client->bus;
	int ret = 0;

	mutex_lock(&cam_bus_lock);
	if (client->active)
		goto out;
	if (bus->active_count == 0) {
		ret = pinctrl_select_state(bus->pins, bus->pins_active);
		if (ret)
			goto out;
	}
	bus->active_count++;
	client->active = true;
out:
	mutex_unlock(&cam_bus_lock);
	return ret;
}
EXPORT_SYMBOL_GPL(s10_cam_bus_pins_acquire);

/**
 * s10_cam_bus_pins_release - restore "default" idle pin state on last user
 * @client: bus-pinctrl handle returned by s10_cam_bus_pins_get()
 *
 * Callers should release pins before disabling bus pull-up supplies.
 */
void s10_cam_bus_pins_release(struct s10_cam_bus_client *client)
{
	struct s10_cam_bus *bus = client->bus;

	mutex_lock(&cam_bus_lock);
	if (!client->active)
		goto out;
	client->active = false;
	if (--bus->active_count == 0)
		pinctrl_select_state(bus->pins, bus->pins_idle);
out:
	mutex_unlock(&cam_bus_lock);
}
EXPORT_SYMBOL_GPL(s10_cam_bus_pins_release);

MODULE_DESCRIPTION("Galaxy S10 shared camera I2C bus pinctrl refcounter");
MODULE_LICENSE("GPL");
