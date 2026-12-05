/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __S10_CAM_BUS_H
#define __S10_CAM_BUS_H

struct device;
struct i2c_adapter;
struct s10_cam_bus_client;

struct s10_cam_bus_client *s10_cam_bus_pins_get(struct device *dev,
						struct i2c_adapter *adap);
int s10_cam_bus_pins_acquire(struct s10_cam_bus_client *client);
void s10_cam_bus_pins_release(struct s10_cam_bus_client *client);

#endif /* __S10_CAM_BUS_H */
