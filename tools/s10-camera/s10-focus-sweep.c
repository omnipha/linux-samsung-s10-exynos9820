// SPDX-License-Identifier: GPL-2.0
/*
 * Contrast-based autofocus sweep for Galaxy S10 (beyond1lte / beyond2lte) cameras.
 *
 * Opens the sensor, CSIS receiver, capture video node, and associated AK7374
 * VCM lens subdev (found via media controller ancillary link or /sys/class/video4linux),
 * optionally runs proportional auto-exposure, sweeps V4L2_CID_FOCUS_ABSOLUTE
 * while streaming raw SGRBG10 frames, and reports central-ROI mean luma,
 * Tenengrad gradient energy, and Laplacian variance.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/media.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "s10-ae.h"

struct cam_profile {
	const char *name;
	const char *sensor_prefix;
	const char *csis_dev;
	const char *lens_prefix;
	unsigned int width;
	unsigned int height;
	int default_exposure;
	int default_gain;
	bool muxed;
};

static const struct cam_profile profiles[] = {
	{ "s5k2l4", "s5k2l4 ", "17030000.camera-csis", "ak7374 ", 2016, 1512, 25232, 512, false },
	{ "s5k3m3", "s5k3m3 ", "17050000.camera-csis", "ak7374 ", 2016, 1512, 1611, 512, true },
	{ "s5k3j1", "s5k3j1 ", "17050000.camera-csis", "ak7374 ", 1824, 1368, 687, 128, true },
};

static int set_pad_fmt(int fd, unsigned int pad, unsigned int w, unsigned int h)
{
	struct v4l2_subdev_format fmt;

	memset(&fmt, 0, sizeof(fmt));
	fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	fmt.pad = pad;
	fmt.format.width = w;
	fmt.format.height = h;
	fmt.format.code = MEDIA_BUS_FMT_SGRBG10_1X10;
	return ioctl(fd, VIDIOC_SUBDEV_S_FMT, &fmt);
}

static void score_frame_roi(const uint16_t *pix, unsigned int w, unsigned int h,
			    unsigned int stride_px, int bin, double *mean_out,
			    double *lap_var_out, double *tenengrad_out,
			    double *norm_lap_out)
{
	unsigned int x0 = (w / 4) & ~1u;
	unsigned int x1 = ((w * 3) / 4) & ~1u;
	unsigned int y0 = (h / 4) & ~1u;
	unsigned int y1 = ((h * 3) / 4) & ~1u;
	double sum = 0.0, lap_sum = 0.0, lap_sq_sum = 0.0, ten_sum = 0.0;
	uint64_t count = 0;
	unsigned int x, y;

	if (bin <= 1) {
		/* Sample green Bayer sites (even y, even x) in SGRBG10 at stride 2. */
		for (y = y0 + 2; y + 2 < y1; y += 2) {
			const uint16_t *row_m = pix + (y - 2) * stride_px;
			const uint16_t *row_c = pix + y * stride_px;
			const uint16_t *row_p = pix + (y + 2) * stride_px;

			for (x = x0 + 2; x + 2 < x1; x += 2) {
				double c = (double)(row_c[x] & 0x3ff);
				double l = (double)(row_c[x - 2] & 0x3ff);
				double r = (double)(row_c[x + 2] & 0x3ff);
				double u = (double)(row_m[x] & 0x3ff);
				double d = (double)(row_p[x] & 0x3ff);
				double lap = 4.0 * c - l - r - u - d;
				double gx = r - l;
				double gy = d - u;

				sum += c;
				lap_sum += lap;
				lap_sq_sum += lap * lap;
				ten_sum += gx * gx + gy * gy;
				count++;
			}
		}
	} else {
		/* Average bin x bin same-channel green sites (G0) to suppress shot noise. */
		unsigned int gw = w / 2, gh = h / 2;
		unsigned int b = (unsigned int)bin;
		unsigned int bw = gw / b, bh = gh / b;
		double *grid;
		unsigned int bx, by;

		if (bw < 4 || bh < 4) {
			*mean_out = 0.0;
			*lap_var_out = 0.0;
			*tenengrad_out = 0.0;
			if (norm_lap_out)
				*norm_lap_out = 0.0;
			return;
		}
		grid = calloc((size_t)bw * bh, sizeof(*grid));
		if (!grid) {
			*mean_out = 0.0;
			*lap_var_out = 0.0;
			*tenengrad_out = 0.0;
			if (norm_lap_out)
				*norm_lap_out = 0.0;
			return;
		}
		for (by = 0; by < bh; by++) {
			unsigned int gy0 = by * b * 2;

			for (bx = 0; bx < bw; bx++) {
				unsigned int gx0 = bx * b * 2;
				double bsum = 0.0;
				unsigned int dy, dx;

				for (dy = 0; dy < b; dy++) {
					const uint16_t *row = pix + (gy0 + dy * 2) * stride_px;

					for (dx = 0; dx < b; dx++)
						bsum += (double)(row[gx0 + dx * 2] & 0x3ff);
				}
				grid[by * bw + bx] = bsum / (double)(b * b);
			}
		}
		for (by = bh / 4; by < (bh * 3) / 4; by++) {
			if (by == 0 || by + 1 >= bh)
				continue;
			for (bx = bw / 4; bx < (bw * 3) / 4; bx++) {
				if (bx == 0 || bx + 1 >= bw)
					continue;
				double c = grid[by * bw + bx];
				double l = grid[by * bw + bx - 1];
				double r = grid[by * bw + bx + 1];
				double u = grid[(by - 1) * bw + bx];
				double d = grid[(by + 1) * bw + bx];
				double lap = 4.0 * c - l - r - u - d;
				double gx = r - l;
				double gy = d - u;

				sum += c;
				lap_sum += lap;
				lap_sq_sum += lap * lap;
				ten_sum += gx * gx + gy * gy;
				count++;
			}
		}
		free(grid);
	}

	if (!count) {
		*mean_out = 0.0;
		*lap_var_out = 0.0;
		*tenengrad_out = 0.0;
		if (norm_lap_out)
			*norm_lap_out = 0.0;
		return;
	}
	double mean = sum / (double)count;
	double lap_mean = lap_sum / (double)count;
	double lap_var = (lap_sq_sum / (double)count) - (lap_mean * lap_mean);
	double sig = mean - 64.0;

	if (sig < 1.0)
		sig = 1.0;
	*mean_out = mean;
	*lap_var_out = lap_var;
	*tenengrad_out = ten_sum / (double)count;
	if (norm_lap_out)
		*norm_lap_out = lap_var / (sig * sig);
}

int main(int argc, char **argv)
{
	const struct cam_profile *prof = &profiles[0];
	int min_pos = 0, max_pos = 511, step = 32, settle_ms = 35;
	int exposure = -1, gain = -1, vblank = -1, target_luma = 320, bin = 1;
	bool auto_exposure = false;
	unsigned int bufcount = 4, discard = 2;
	const char *out_best = NULL;
	char *s5k_path = NULL, *csis_path = NULL, *vid_path = NULL;
	char *media_path = NULL, *lens_path = NULL;
	char sensor_entity[256] = "", lens_entity[256] = "";
	char csis_subdev[64], bus_info[64];
	int s5k_fd = -1, csis_fd = -1, vid_fd = -1, lens_fd = -1;
	struct s10_ae_buf bufs[8];
	struct v4l2_format fmt;
	struct v4l2_requestbuffers req;
	struct v4l2_queryctrl qctrl;
	struct v4l2_control ctrl;
	enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	bool streaming = false;
	int best_pos = -1;
	double best_lap = -1.0, min_lap = 1e30;
	double best_norm_lap = -1.0, min_norm_lap = 1e30;
	int pos, i, rc = 1;

	memset(bufs, 0, sizeof(bufs));
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--step") && i + 1 < argc) {
			step = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--min") && i + 1 < argc) {
			min_pos = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--max") && i + 1 < argc) {
			max_pos = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--settle-ms") && i + 1 < argc) {
			settle_ms = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--exposure") && i + 1 < argc) {
			exposure = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--gain") && i + 1 < argc) {
			gain = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--vblank") && i + 1 < argc) {
			vblank = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--bin") && i + 1 < argc) {
			bin = (int)strtol(argv[++i], NULL, 0);
			if (bin < 1)
				bin = 1;
		} else if (!strcmp(argv[i], "--ae") || !strcmp(argv[i], "--auto-exposure")) {
			auto_exposure = true;
		} else if (!strcmp(argv[i], "--target-luma") && i + 1 < argc) {
			target_luma = (int)strtol(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--out-best") && i + 1 < argc) {
			out_best = argv[++i];
		} else if (argv[i][0] != '-') {
			size_t p;

			for (p = 0; p < sizeof(profiles) / sizeof(profiles[0]); p++) {
				if (!strcmp(argv[i], profiles[p].name)) {
					prof = &profiles[p];
					break;
				}
			}
			if (p == sizeof(profiles) / sizeof(profiles[0])) {
				fprintf(stderr, "unknown sensor '%s' (use s5k2l4, s5k3m3, s5k3j1)\n", argv[i]);
				return 1;
			}
		} else {
			fprintf(stderr,
				"usage: %s [s5k2l4|s5k3m3|s5k3j1] [--min N] [--max N] [--step N] "
				"[--settle-ms N] [--exposure N] [--gain N] [--vblank N] [--bin N] "
				"[--ae] [--target-luma N] [--out-best FILE]\n",
				argv[0]);
			return 1;
		}
	}

	if (!auto_exposure) {
		if (exposure < 0)
			exposure = prof->default_exposure;
		if (gain < 0)
			gain = prof->default_gain;
	}
	if (step < 1)
		step = 1;

	snprintf(csis_subdev, sizeof(csis_subdev), "csis-%s", prof->csis_dev);
	snprintf(bus_info, sizeof(bus_info), "platform:%s", prof->csis_dev);

	s5k_path = s10_find_v4l_dev("v4l-subdev", prof->sensor_prefix, false, NULL,
				    sensor_entity, sizeof(sensor_entity));
	csis_path = s10_find_v4l_dev("v4l-subdev", csis_subdev, true, prof->csis_dev, NULL, 0);
	vid_path = s10_find_v4l_dev("video", "exynos9820-csis capture", true, prof->csis_dev, NULL, 0);
	media_path = s10_find_media_dev(bus_info);
	if (!s5k_path || !csis_path || !vid_path || !media_path) {
		fprintf(stderr, "missing V4L2/media devices for %s\n", prof->name);
		goto out;
	}

	lens_path = s10_find_lens_dev(media_path, sensor_entity, csis_subdev,
				      prof->muxed, lens_entity, sizeof(lens_entity));
	if (!lens_path) {
		fprintf(stderr, "no ancillary lens-focus subdev linked to %s\n", sensor_entity);
		goto out;
	}

	printf("sensor=%s (%s) lens=%s (%s) capture=%s media=%s\n",
	       sensor_entity, s5k_path, lens_entity, lens_path, vid_path, media_path);

	s5k_fd = open(s5k_path, O_RDWR);
	csis_fd = open(csis_path, O_RDWR);
	lens_fd = open(lens_path, O_RDWR);
	vid_fd = open(vid_path, O_RDWR | O_NONBLOCK);
	if (s5k_fd < 0 || csis_fd < 0 || lens_fd < 0 || vid_fd < 0) {
		fprintf(stderr, "open failed: %s\n", strerror(errno));
		goto out;
	}

	memset(&qctrl, 0, sizeof(qctrl));
	qctrl.id = V4L2_CID_FOCUS_ABSOLUTE;
	if (ioctl(lens_fd, VIDIOC_QUERYCTRL, &qctrl) < 0) {
		fprintf(stderr, "lens QUERYCTRL(V4L2_CID_FOCUS_ABSOLUTE): %s\n", strerror(errno));
		goto out;
	}
	printf("lens_ctrl min=%d max=%d step=%d default=%d\n",
	       qctrl.minimum, qctrl.maximum, qctrl.step, qctrl.default_value);
	if (min_pos < qctrl.minimum)
		min_pos = qctrl.minimum;
	if (max_pos > qctrl.maximum)
		max_pos = qctrl.maximum;

	if (set_pad_fmt(s5k_fd, 0, prof->width, prof->height) < 0 ||
	    set_pad_fmt(csis_fd, 0, prof->width, prof->height) < 0) {
		fprintf(stderr, "pad S_FMT failed: %s\n", strerror(errno));
		goto out;
	}

	if (vblank >= 0) {
		ctrl.id = V4L2_CID_VBLANK;
		ctrl.value = vblank;
		ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl);
	}
	if (!auto_exposure) {
		ctrl.id = V4L2_CID_EXPOSURE;
		ctrl.value = exposure;
		ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl);
		ctrl.id = V4L2_CID_ANALOGUE_GAIN;
		ctrl.value = gain;
		ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl);
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width = prof->width;
	fmt.fmt.pix.height = prof->height;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_SGRBG10;
	fmt.fmt.pix.field = V4L2_FIELD_NONE;
	if (ioctl(vid_fd, VIDIOC_S_FMT, &fmt) < 0) {
		fprintf(stderr, "VIDIOC_S_FMT: %s\n", strerror(errno));
		goto out;
	}

	memset(&req, 0, sizeof(req));
	req.count = bufcount;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;
	if (ioctl(vid_fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
		fprintf(stderr, "VIDIOC_REQBUFS: %s\n", strerror(errno));
		goto out;
	}
	bufcount = req.count;

	for (i = 0; i < (int)bufcount; i++) {
		struct v4l2_buffer buf;

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = (unsigned int)i;
		if (ioctl(vid_fd, VIDIOC_QUERYBUF, &buf) < 0)
			goto out;
		bufs[i].length = buf.length;
		bufs[i].start = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED,
				     vid_fd, buf.m.offset);
		if (bufs[i].start == MAP_FAILED) {
			bufs[i].start = NULL;
			goto out;
		}
		if (ioctl(vid_fd, VIDIOC_QBUF, &buf) < 0)
			goto out;
	}

	if (ioctl(vid_fd, VIDIOC_STREAMON, &type) < 0) {
		fprintf(stderr, "VIDIOC_STREAMON: %s\n", strerror(errno));
		goto out;
	}
	streaming = true;

	if (auto_exposure) {
		struct s10_ae_params ae = {
			.s5k_fd = s5k_fd,
			.vid_fd = vid_fd,
			.bufs = bufs,
			.bufcount = bufcount,
			.width = fmt.fmt.pix.width,
			.height = fmt.fmt.pix.height,
			.stride_px = fmt.fmt.pix.bytesperline / 2,
			.discard_frames = discard,
			.target_luma = target_luma,
			.init_exposure = exposure,
			.init_gain = gain,
		};

		if (s10_run_auto_exposure(&ae) < 0) {
			fprintf(stderr, "auto-exposure failed\n");
			goto out;
		}
		printf("AE_RESULT exposure=%d gain=%d mean=%.3f sat_pct=%.2f\n",
		       ae.out_exposure, ae.out_gain, ae.out_mean, ae.out_sat_pct);
		fflush(stdout);
	}

	for (pos = min_pos; pos <= max_pos; pos += step) {
		void *frame_ptr = NULL;
		size_t frame_bytes = 0;
		double mean = 0.0, lap_var = 0.0, tenengrad = 0.0, norm_lap = 0.0;
		struct v4l2_buffer qbuf;
		int idx;

		ctrl.id = V4L2_CID_FOCUS_ABSOLUTE;
		ctrl.value = pos;
		if (ioctl(lens_fd, VIDIOC_S_CTRL, &ctrl) < 0) {
			fprintf(stderr, "S_CTRL(focus=%d): %s\n", pos, strerror(errno));
			goto out;
		}
		if (ioctl(lens_fd, VIDIOC_G_CTRL, &ctrl) < 0 || ctrl.value != pos) {
			fprintf(stderr, "G_CTRL mismatch at %d (got %d)\n", pos, ctrl.value);
			goto out;
		}
		if (settle_ms > 0)
			usleep((useconds_t)settle_ms * 1000);

		idx = s10_grab_settled_frame(vid_fd, bufs, bufcount, discard,
					     &frame_ptr, &frame_bytes);
		if (idx < 0) {
			fprintf(stderr, "frame capture failed at pos=%d\n", pos);
			goto out;
		}

		score_frame_roi((const uint16_t *)frame_ptr, fmt.fmt.pix.width, fmt.fmt.pix.height,
				fmt.fmt.pix.bytesperline / 2, bin, &mean, &lap_var, &tenengrad,
				&norm_lap);

		memset(&qbuf, 0, sizeof(qbuf));
		qbuf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		qbuf.memory = V4L2_MEMORY_MMAP;
		qbuf.index = (unsigned int)idx;
		if (ioctl(vid_fd, VIDIOC_QBUF, &qbuf) < 0)
			goto out;

		if (bin > 1)
			printf("pos=%3d mean=%.3f laplacian_var=%.3f norm_lap=%.6f tenengrad=%.3f\n",
			       pos, mean, lap_var, norm_lap, tenengrad);
		else
			printf("pos=%3d mean=%.3f laplacian_var=%.3f tenengrad=%.3f\n",
			       pos, mean, lap_var, tenengrad);
		fflush(stdout);

		if (lap_var > best_lap) {
			best_lap = lap_var;
			best_pos = pos;
		}
		if (lap_var < min_lap)
			min_lap = lap_var;
		if (norm_lap > best_norm_lap)
			best_norm_lap = norm_lap;
		if (norm_lap < min_norm_lap)
			min_norm_lap = norm_lap;
	}

	if (bin > 1)
		printf("SUMMARY sensor=%s bin=%d best_pos=%d best_lap=%.3f min_lap=%.3f ratio=%.4f norm_ratio=%.4f\n",
		       prof->name, bin, best_pos, best_lap, min_lap,
		       min_lap > 0.0 ? best_lap / min_lap : 0.0,
		       min_norm_lap > 0.0 ? best_norm_lap / min_norm_lap : 0.0);
	else
		printf("SUMMARY sensor=%s best_pos=%d best_lap=%.3f min_lap=%.3f ratio=%.4f\n",
		       prof->name, best_pos, best_lap, min_lap,
		       min_lap > 0.0 ? best_lap / min_lap : 0.0);

	if (out_best && best_pos >= 0) {
		void *frame_ptr = NULL;
		size_t frame_bytes = 0;
		FILE *f;
		int idx;

		ctrl.id = V4L2_CID_FOCUS_ABSOLUTE;
		ctrl.value = best_pos;
		if (ioctl(lens_fd, VIDIOC_S_CTRL, &ctrl) == 0) {
			usleep((useconds_t)settle_ms * 1000);
			idx = s10_grab_settled_frame(vid_fd, bufs, bufcount, discard,
						     &frame_ptr, &frame_bytes);
			if (idx >= 0) {
				f = fopen(out_best, "wb");
				if (f) {
					fwrite(frame_ptr, 1, frame_bytes, f);
					fclose(f);
					printf("SAVED_BEST path=%s bytes=%zu pos=%d\n",
					       out_best, frame_bytes, best_pos);
				}
			}
		}
	}

	rc = 0;

out:
	if (streaming)
		ioctl(vid_fd, VIDIOC_STREAMOFF, &type);
	for (i = 0; i < (int)bufcount; i++) {
		if (bufs[i].start)
			munmap(bufs[i].start, bufs[i].length);
	}
	if (vid_fd >= 0)
		close(vid_fd);
	if (lens_fd >= 0)
		close(lens_fd);
	if (csis_fd >= 0)
		close(csis_fd);
	if (s5k_fd >= 0)
		close(s5k_fd);
	free(lens_path);
	free(media_path);
	free(vid_path);
	free(csis_path);
	free(s5k_path);
	return rc;
}
