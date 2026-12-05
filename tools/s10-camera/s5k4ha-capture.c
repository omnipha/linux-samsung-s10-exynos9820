// SPDX-License-Identifier: GPL-2.0
/*
 * Capture one raw frame from the front secondary S5K4HA sensor on beyond2lte.
 */

#include "s5k-capture-common.h"

static const struct s5k_capture_cfg s5k4ha_cfg = {
	.sensor_name = "s5k4ha",
	.sensor_prefix = "s5k4ha ",
	.desc = "front sub camera",
	.default_csis_dev = "17090000.camera-csis",
	.default_outfile = "/root/s5k4ha-frame.raw",
	.default_w = 768,
	.default_h = 576,
	.env_prefix = "S5K4HA_",
	.muxed_csis = false,
};

int main(int argc, char **argv)
{
	return s5k_capture_run(&s5k4ha_cfg, argc, argv);
}
