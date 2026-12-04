// SPDX-License-Identifier: GPL-2.0
/*
 * Capture one raw frame from the rear telephoto S5K3M3 sensor on beyond2lte.
 *
 * S5K3M3 shares CSIS2 (17050000.camera-csis) with the front S5K3J1 sensor
 * behind camera-subcam-mux.  Default resolution is 2016x1512 (4 x 5.81 MiB +
 * 5.81 MiB CSIS scratch = ~29.1 MiB CMA, fitting within the 60 MiB CMA pool;
 * full 4032x3024 exceeds 60 MiB CMA).
 */

#include "s5k-capture-common.h"

static const struct s5k_capture_cfg s5k3m3_cfg = {
	.sensor_name = "s5k3m3",
	.sensor_prefix = "s5k3m3 ",
	.desc = "telephoto camera",
	.default_csis_dev = "17050000.camera-csis",
	.default_outfile = "/root/s5k3m3-frame.raw",
	.default_w = 2016,
	.default_h = 1512,
	.env_prefix = "S5K3M3_",
	.muxed_csis = true,
};

int main(int argc, char **argv)
{
	return s5k_capture_run(&s5k3m3_cfg, argc, argv);
}
