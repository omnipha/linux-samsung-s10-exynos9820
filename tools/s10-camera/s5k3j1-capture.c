// SPDX-License-Identifier: GPL-2.0
/*
 * Capture one raw frame from the front S5K3J1 sensor on beyond2lte.
 */

#include "s5k-capture-common.h"

static const struct s5k_capture_cfg s5k3j1_cfg = {
	.sensor_name = "s5k3j1",
	.sensor_prefix = "s5k3j1 ",
	.desc = "front camera",
	.default_csis_dev = "17050000.camera-csis",
	.default_outfile = "/root/s5k3j1-frame.raw",
	.default_w = 1824,
	.default_h = 1368,
	.env_prefix = "S5K3J1_",
	.muxed_csis = true,
};

int main(int argc, char **argv)
{
	return s5k_capture_run(&s5k3j1_cfg, argc, argv);
}
