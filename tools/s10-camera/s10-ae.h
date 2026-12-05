/* SPDX-License-Identifier: GPL-2.0 */
#ifndef S10_AE_H
#define S10_AE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct s10_ae_buf {
	void *start;
	size_t length;
};

struct s10_ae_params {
	int s5k_fd;
	int vid_fd;
	const struct s10_ae_buf *bufs;
	unsigned int bufcount;
	unsigned int width;
	unsigned int height;
	unsigned int stride_px;
	unsigned int discard_frames;
	int target_luma;
	int init_exposure;
	int init_gain;
	int out_exposure;
	int out_gain;
	double out_mean;
	double out_sat_pct;
};

char *s10_find_v4l_dev(const char *node_prefix, const char *name_prefix,
		       bool exact, const char *want_dev,
		       char *found_name, size_t found_len);

char *s10_find_media_dev(const char *want_bus_info);

char *s10_find_lens_dev(const char *media_path, const char *sensor_name,
			const char *csis_name, bool muxed,
			char *lens_name_out, size_t lens_name_len);

int s10_grab_settled_frame(int vid_fd, const struct s10_ae_buf *bufs,
			   unsigned int bufcount, unsigned int discard,
			   void **out_ptr, size_t *out_bytes);

void s10_measure_roi_luma(const uint16_t *pix, unsigned int w, unsigned int h,
			  unsigned int stride_px, double *mean_out,
			  double *sat_pct_out);

int s10_run_auto_exposure(struct s10_ae_params *p);

#endif
