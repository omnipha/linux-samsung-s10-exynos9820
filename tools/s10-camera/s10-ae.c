// SPDX-License-Identifier: GPL-2.0
/*
 * Shared V4L2 device/lens discovery, settled-frame grabber, and simple
 * proportional auto-exposure for Exynos9820 S5K raw Bayer sensors.
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/media.h>
#include <linux/videodev2.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "s10-ae.h"

static bool sysfs_dev_matches(const char *node_name, const char *want_dev)
{
	char linkpath[512], resolved[PATH_MAX];
	const char *base;

	if (!want_dev)
		return true;
	snprintf(linkpath, sizeof(linkpath), "/sys/class/video4linux/%s/device",
		 node_name);
	if (!realpath(linkpath, resolved))
		return false;
	base = strrchr(resolved, '/');
	base = base ? base + 1 : resolved;
	return strcmp(base, want_dev) == 0;
}

/**
 * s10_find_v4l_dev - Find a /dev/v4l-subdev* or /dev/video* node by name.
 * Returns a newly allocated device path or NULL when not found.
 */
char *s10_find_v4l_dev(const char *node_prefix, const char *name_prefix,
		       bool exact, const char *want_dev,
		       char *found_name, size_t found_len)
{
	DIR *d = opendir("/sys/class/video4linux");
	struct dirent *de;

	if (!d)
		return NULL;
	while ((de = readdir(d))) {
		char namefile[512], name[256], path[256];
		FILE *f;
		size_t len;
		bool match;

		if (de->d_name[0] == '.' ||
		    (node_prefix &&
		     strncmp(de->d_name, node_prefix, strlen(node_prefix))))
			continue;
		snprintf(namefile, sizeof(namefile),
			 "/sys/class/video4linux/%s/name", de->d_name);
		f = fopen(namefile, "r");
		if (!f)
			continue;
		len = fread(name, 1, sizeof(name) - 1, f);
		fclose(f);
		name[len] = '\0';
		if (len && name[len - 1] == '\n')
			name[len - 1] = '\0';

		match = exact ? !strcmp(name, name_prefix)
			      : !strncmp(name, name_prefix, strlen(name_prefix));
		if (!match || !sysfs_dev_matches(de->d_name, want_dev))
			continue;

		if (found_name && found_len)
			snprintf(found_name, found_len, "%s", name);
		snprintf(path, sizeof(path), "/dev/%s", de->d_name);
		closedir(d);
		return strdup(path);
	}
	closedir(d);
	return NULL;
}

/**
 * s10_find_media_dev - Locate /dev/media* matching @want_bus_info.
 */
char *s10_find_media_dev(const char *want_bus_info)
{
	DIR *d = opendir("/dev");
	struct dirent *de;

	if (!d)
		return NULL;
	while ((de = readdir(d))) {
		struct media_device_info info;
		char path[256];
		int fd;

		if (strncmp(de->d_name, "media", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/%s", de->d_name);
		fd = open(path, O_RDWR);
		if (fd < 0)
			continue;
		memset(&info, 0, sizeof(info));
		if (ioctl(fd, MEDIA_IOC_DEVICE_INFO, &info) == 0 &&
		    strcmp(info.bus_info, want_bus_info) == 0) {
			close(fd);
			closedir(d);
			return strdup(path);
		}
		close(fd);
	}
	closedir(d);
	return NULL;
}

/**
 * s10_find_lens_dev - Enable sensor->CSIS link and resolve ancillary lens subdev.
 */
char *s10_find_lens_dev(const char *media_path, const char *sensor_name,
			const char *csis_name, bool muxed,
			char *lens_name_out, size_t lens_name_len)
{
	struct media_entity_desc ent, sensor_ent, csis_ent;
	struct media_v2_topology topo;
	struct media_v2_entity *ents = NULL;
	struct media_v2_link *links = NULL;
	struct media_v2_interface *ifaces = NULL;
	bool have_sensor = false, have_csis = false;
	__u64 sensor_v2_id = 0, lens_v2_id = 0;
	int fd, ret = -1;
	char *lens_path = NULL;
	unsigned int i;

	fd = open(media_path, O_RDWR);
	if (fd < 0)
		return NULL;

	memset(&ent, 0, sizeof(ent));
	ent.id = MEDIA_ENT_ID_FLAG_NEXT;
	while (ioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
		if (strcmp(ent.name, sensor_name) == 0) {
			sensor_ent = ent;
			have_sensor = true;
		} else if (strcmp(ent.name, csis_name) == 0) {
			csis_ent = ent;
			have_csis = true;
		}
		ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
	}
	if (!have_sensor || !have_csis)
		goto out;

	if (muxed) {
		memset(&ent, 0, sizeof(ent));
		ent.id = MEDIA_ENT_ID_FLAG_NEXT;
		while (ioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
			if (ent.id != sensor_ent.id && ent.id != csis_ent.id &&
			    ent.links > 0) {
				struct media_pad_desc *opads = ent.pads ?
					calloc(ent.pads, sizeof(*opads)) : NULL;
				struct media_link_desc *olinks =
					calloc(ent.links, sizeof(*olinks));
				struct media_links_enum oe = {
					.entity = ent.id,
					.pads = opads,
					.links = olinks,
				};

				if (olinks && ioctl(fd, MEDIA_IOC_ENUM_LINKS, &oe) == 0) {
					for (i = 0; i < ent.links; i++) {
						if (olinks[i].sink.entity == csis_ent.id &&
						    (olinks[i].flags & MEDIA_LNK_FL_ENABLED) &&
						    !(olinks[i].flags & MEDIA_LNK_FL_IMMUTABLE)) {
							olinks[i].flags &= ~MEDIA_LNK_FL_ENABLED;
							ioctl(fd, MEDIA_IOC_SETUP_LINK, &olinks[i]);
						}
					}
				}
				free(opads);
				free(olinks);
			}
			ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
		}
	}

	if (sensor_ent.links > 0) {
		struct media_pad_desc *spads = sensor_ent.pads ?
			calloc(sensor_ent.pads, sizeof(*spads)) : NULL;
		struct media_link_desc *slinks =
			calloc(sensor_ent.links, sizeof(*slinks));
		struct media_links_enum se = {
			.entity = sensor_ent.id,
			.pads = spads,
			.links = slinks,
		};

		if (slinks && ioctl(fd, MEDIA_IOC_ENUM_LINKS, &se) == 0) {
			for (i = 0; i < sensor_ent.links; i++) {
				if (slinks[i].sink.entity == csis_ent.id) {
					if (!(slinks[i].flags & MEDIA_LNK_FL_ENABLED)) {
						slinks[i].flags |= MEDIA_LNK_FL_ENABLED;
						if (ioctl(fd, MEDIA_IOC_SETUP_LINK, &slinks[i]) < 0)
							goto free_sensor_links;
					}
					ret = 0;
					break;
				}
			}
		}
free_sensor_links:
		free(spads);
		free(slinks);
	}
	if (ret < 0)
		goto out;

	memset(&topo, 0, sizeof(topo));
	if (ioctl(fd, MEDIA_IOC_G_TOPOLOGY, &topo) < 0)
		goto out;

	ents = calloc(topo.num_entities ?: 1, sizeof(*ents));
	links = calloc(topo.num_links ?: 1, sizeof(*links));
	ifaces = calloc(topo.num_interfaces ?: 1, sizeof(*ifaces));
	if (!ents || !links || !ifaces)
		goto out;

	topo.ptr_entities = (uintptr_t)ents;
	topo.ptr_links = (uintptr_t)links;
	topo.ptr_interfaces = (uintptr_t)ifaces;
	topo.ptr_pads = 0;
	topo.num_pads = 0;
	if (ioctl(fd, MEDIA_IOC_G_TOPOLOGY, &topo) < 0)
		goto out;

	for (i = 0; i < topo.num_entities; i++) {
		if (strcmp(ents[i].name, sensor_name) == 0) {
			sensor_v2_id = ents[i].id;
			break;
		}
	}
	if (!sensor_v2_id)
		goto out;

	for (i = 0; i < topo.num_links; i++) {
		if ((links[i].flags & MEDIA_LNK_FL_LINK_TYPE) == MEDIA_LNK_FL_ANCILLARY_LINK &&
		    links[i].source_id == sensor_v2_id) {
			lens_v2_id = links[i].sink_id;
			break;
		}
	}
	if (!lens_v2_id)
		goto out;

	for (i = 0; i < topo.num_entities; i++) {
		if (ents[i].id == lens_v2_id) {
			lens_path = s10_find_v4l_dev("v4l-subdev", ents[i].name,
						     true, NULL,
						     lens_name_out, lens_name_len);
			break;
		}
	}

out:
	free(ents);
	free(links);
	free(ifaces);
	close(fd);
	return lens_path;
}

/**
 * s10_grab_settled_frame - Flush stale queued buffers and return a settled frame.
 * Caller must re-queue the returned buffer index with VIDIOC_QBUF.
 */
int s10_grab_settled_frame(int vid_fd, const struct s10_ae_buf *bufs,
			   unsigned int bufcount, unsigned int discard,
			   void **out_ptr, size_t *out_bytes)
{
	unsigned int n, total = discard + 1, drained = 0;
	int last_idx = -1;

	while (drained < bufcount * 2) {
		struct v4l2_buffer buf;

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		if (ioctl(vid_fd, VIDIOC_DQBUF, &buf) < 0) {
			if (errno == EAGAIN)
				break;
			return -1;
		}
		if (ioctl(vid_fd, VIDIOC_QBUF, &buf) < 0)
			return -1;
		drained++;
	}

	for (n = 0; n < total; n++) {
		struct v4l2_buffer buf;
		int tries;

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		for (tries = 0; tries < 300; tries++) {
			if (ioctl(vid_fd, VIDIOC_DQBUF, &buf) == 0)
				break;
			if (errno != EAGAIN)
				return -1;
			usleep(10000);
		}
		if (tries == 300)
			return -1;

		if (n + 1 < total) {
			if (ioctl(vid_fd, VIDIOC_QBUF, &buf) < 0)
				return -1;
		} else {
			last_idx = (int)buf.index;
			*out_ptr = bufs[buf.index].start;
			*out_bytes = buf.bytesused;
		}
	}
	return last_idx;
}

/**
 * s10_measure_roi_luma - Compute central-ROI green-channel mean and saturation %.
 */
void s10_measure_roi_luma(const uint16_t *pix, unsigned int w, unsigned int h,
			  unsigned int stride_px, double *mean_out,
			  double *sat_pct_out)
{
	unsigned int x0 = (w / 4) & ~1u;
	unsigned int x1 = ((w * 3) / 4) & ~1u;
	unsigned int y0 = (h / 4) & ~1u;
	unsigned int y1 = ((h * 3) / 4) & ~1u;
	double sum = 0.0;
	uint64_t count = 0, sat_count = 0;
	unsigned int x, y;

	/* Green sites (even y, even x) in SGRBG10. */
	for (y = y0 + 2; y + 2 < y1; y += 2) {
		const uint16_t *row = pix + y * stride_px;

		for (x = x0 + 2; x + 2 < x1; x += 2) {
			uint16_t v = row[x] & 0x3ff;

			sum += (double)v;
			if (v >= 1000)
				sat_count++;
			count++;
		}
	}

	if (!count) {
		*mean_out = 0.0;
		*sat_pct_out = 0.0;
		return;
	}
	*mean_out = sum / (double)count;
	*sat_pct_out = (double)sat_count * 100.0 / (double)count;
}

static int clamp_int(int v, int lo, int hi)
{
	if (v < lo)
		return lo;
	if (v > hi)
		return hi;
	return v;
}

static int set_s5k_ctrl(int s5k_fd, uint32_t id, int value)
{
	struct v4l2_control ctrl = {
		.id = id,
		.value = value,
	};

	return ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl);
}

/**
 * s10_run_auto_exposure - Converge sensor exposure and gain toward target_luma.
 */
int s10_run_auto_exposure(struct s10_ae_params *p)
{
	struct v4l2_queryctrl qexp, qgain;
	int exp_min, exp_max, gain_min, gain_max, base_gain;
	int exp, gain, target, iter;
	double mean = 0.0, sat_pct = 0.0;

	memset(&qexp, 0, sizeof(qexp));
	qexp.id = V4L2_CID_EXPOSURE;
	if (ioctl(p->s5k_fd, VIDIOC_QUERYCTRL, &qexp) < 0)
		return -1;

	memset(&qgain, 0, sizeof(qgain));
	qgain.id = V4L2_CID_ANALOGUE_GAIN;
	if (ioctl(p->s5k_fd, VIDIOC_QUERYCTRL, &qgain) < 0)
		return -1;

	exp_min = qexp.minimum;
	exp_max = qexp.maximum;
	gain_min = qgain.minimum;
	gain_max = qgain.maximum;
	base_gain = clamp_int(128, gain_min, gain_max);

	exp = (p->init_exposure >= 0)
		? clamp_int(p->init_exposure, exp_min, exp_max)
		: clamp_int(exp_max / 4, exp_min, exp_max);
	gain = (p->init_gain >= 0)
		? clamp_int(p->init_gain, gain_min, gain_max)
		: base_gain;
	target = (p->target_luma > 80 && p->target_luma < 900)
		? p->target_luma : 320;

	for (iter = 0; iter < 6; iter++) {
		void *frame_ptr = NULL;
		size_t frame_bytes = 0;
		struct v4l2_buffer qbuf;
		double ev, factor, next_ev, want_exp;
		int idx, new_exp, new_gain;

		if (set_s5k_ctrl(p->s5k_fd, V4L2_CID_EXPOSURE, exp) < 0 ||
		    set_s5k_ctrl(p->s5k_fd, V4L2_CID_ANALOGUE_GAIN, gain) < 0)
			return -1;

		idx = s10_grab_settled_frame(p->vid_fd, p->bufs, p->bufcount,
					     p->discard_frames, &frame_ptr,
					     &frame_bytes);
		if (idx < 0 || frame_bytes < (size_t)p->height * p->stride_px * 2)
			return -1;

		s10_measure_roi_luma((const uint16_t *)frame_ptr, p->width,
				     p->height, p->stride_px, &mean, &sat_pct);

		memset(&qbuf, 0, sizeof(qbuf));
		qbuf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		qbuf.memory = V4L2_MEMORY_MMAP;
		qbuf.index = (unsigned int)idx;
		if (ioctl(p->vid_fd, VIDIOC_QBUF, &qbuf) < 0)
			return -1;

		fprintf(stderr,
			"ae iter=%d exposure=%d gain=%d mean=%.3f sat_pct=%.2f\n",
			iter, exp, gain, mean, sat_pct);

		p->out_exposure = exp;
		p->out_gain = gain;
		p->out_mean = mean;
		p->out_sat_pct = sat_pct;

		if (sat_pct < 5.0 &&
		    mean >= (double)target * 0.80 &&
		    mean <= (double)target * 1.25)
			break;

		ev = (double)exp * (double)gain;
		if (sat_pct >= 10.0) {
			factor = 0.35;
		} else {
			/* S5K raw black pedestal is ~64 LSB in 10-bit mode. */
			const double pedestal = 64.0;
			double cur_net = mean - pedestal;
			double tgt_net = (double)target - pedestal;

			if (cur_net < 4.0)
				cur_net = 4.0;
			if (tgt_net < 16.0)
				tgt_net = 16.0;
			factor = tgt_net / cur_net;
			if (factor < 0.25)
				factor = 0.25;
			if (factor > 4.0)
				factor = 4.0;
		}

		next_ev = ev * factor;
		want_exp = next_ev / (double)base_gain;
		if (want_exp > (double)exp_max) {
			new_exp = exp_max;
			new_gain = (int)llround(next_ev / (double)exp_max);
		} else if (want_exp < (double)exp_min) {
			new_exp = exp_min;
			new_gain = (int)llround(next_ev / (double)exp_min);
		} else {
			new_exp = (int)llround(want_exp);
			new_gain = base_gain;
		}

		new_exp = clamp_int(new_exp, exp_min, exp_max);
		new_gain = clamp_int(new_gain, gain_min, gain_max);
		if (new_exp == exp && new_gain == gain)
			break;

		exp = new_exp;
		gain = new_gain;
	}

	return 0;
}
