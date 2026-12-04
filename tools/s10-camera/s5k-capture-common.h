/* SPDX-License-Identifier: GPL-2.0 */
#ifndef S10_S5K_CAPTURE_COMMON_H
#define S10_S5K_CAPTURE_COMMON_H

#include <stdbool.h>

/**
 * struct s5k_capture_cfg - Per-sensor parameters for CSIS raw capture.
 */
struct s5k_capture_cfg {
	const char *sensor_name;
	const char *sensor_prefix;
	const char *desc;
	const char *default_csis_dev;
	const char *default_outfile;
	unsigned int default_w;
	unsigned int default_h;
	const char *env_prefix;
	bool muxed_csis;
};

int s5k_capture_run(const struct s5k_capture_cfg *cfg, int argc, char **argv);

#endif
