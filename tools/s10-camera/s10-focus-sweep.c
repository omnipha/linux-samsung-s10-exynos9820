// SPDX-License-Identifier: GPL-2.0
/*
 * Contrast-based autofocus sweep for Galaxy S10+ (beyond2lte) cameras.
 *
 * Opens the sensor, CSIS receiver, capture video node, and associated AK7374
 * VCM lens subdev (found via media controller ancillary link or /sys/class/video4linux),
 * sweeps V4L2_CID_FOCUS_ABSOLUTE while streaming raw SGRBG10 frames, and
 * reports central-ROI mean luma, Tenengrad gradient energy, and Laplacian variance.
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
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

struct mmap_buf {
	void *start;
	size_t length;
};

static bool sysfs_dev_matches(const char *node_name, const char *want_dev)
{
	char linkpath[512], resolved[PATH_MAX];
	const char *base;

	if (!want_dev)
		return true;
	snprintf(linkpath, sizeof(linkpath), "/sys/class/video4linux/%s/device", node_name);
	if (!realpath(linkpath, resolved))
		return false;
	base = strrchr(resolved, '/');
	base = base ? base + 1 : resolved;
	return strcmp(base, want_dev) == 0;
}

static char *find_v4l_dev(const char *node_prefix, const char *name_prefix,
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
		    (node_prefix && strncmp(de->d_name, node_prefix, strlen(node_prefix))))
			continue;
		snprintf(namefile, sizeof(namefile), "/sys/class/video4linux/%s/name", de->d_name);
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

static char *find_media_dev(const char *want_bus_info)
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

static char *find_lens_dev_for_sensor(const char *media_path, const char *sensor_name,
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

	/* Disable competing links on muxed CSIS and enable our sensor->CSIS link. */
	if (muxed) {
		memset(&ent, 0, sizeof(ent));
		ent.id = MEDIA_ENT_ID_FLAG_NEXT;
		while (ioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
			if (ent.id != sensor_ent.id && ent.id != csis_ent.id && ent.links > 0) {
				struct media_pad_desc *opads = ent.pads ? calloc(ent.pads, sizeof(*opads)) : NULL;
				struct media_link_desc *olinks = calloc(ent.links, sizeof(*olinks));
				struct media_links_enum oe = { .entity = ent.id, .pads = opads, .links = olinks };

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
		struct media_pad_desc *spads = sensor_ent.pads ? calloc(sensor_ent.pads, sizeof(*spads)) : NULL;
		struct media_link_desc *slinks = calloc(sensor_ent.links, sizeof(*slinks));
		struct media_links_enum se = { .entity = sensor_ent.id, .pads = spads, .links = slinks };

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

	/* Locate the ancillary lens entity linked to sensor_name via G_TOPOLOGY. */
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
			lens_path = find_v4l_dev("v4l-subdev", ents[i].name, true, NULL,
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
			    unsigned int stride_px, double *mean_out,
			    double *lap_var_out, double *tenengrad_out)
{
	unsigned int x0 = (w / 4) & ~1u;
	unsigned int x1 = ((w * 3) / 4) & ~1u;
	unsigned int y0 = (h / 4) & ~1u;
	unsigned int y1 = ((h * 3) / 4) & ~1u;
	double sum = 0.0, lap_sum = 0.0, lap_sq_sum = 0.0, ten_sum = 0.0;
	uint64_t count = 0;
	unsigned int x, y;

	/* Sample green Bayer sites (even y, odd x) at stride 2 so all pixels share one channel. */
	for (y = y0 + 2; y + 2 < y1; y += 2) {
		const uint16_t *row_m = pix + (y - 2) * stride_px;
		const uint16_t *row_c = pix + y * stride_px;
		const uint16_t *row_p = pix + (y + 2) * stride_px;

		for (x = x0 + 3; x + 2 < x1; x += 2) {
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

	if (!count) {
		*mean_out = 0.0;
		*lap_var_out = 0.0;
		*tenengrad_out = 0.0;
		return;
	}
	double lap_mean = lap_sum / (double)count;
	*mean_out = sum / (double)count;
	*lap_var_out = (lap_sq_sum / (double)count) - (lap_mean * lap_mean);
	*tenengrad_out = ten_sum / (double)count;
}

static int grab_settled_frame(int vid_fd, struct mmap_buf *bufs, unsigned int bufcount,
			      unsigned int discard, void **out_ptr, size_t *out_bytes)
{
	unsigned int n, total = discard + 1, drained = 0;
	int last_idx = -1;

	/* Flush frames already completed before/during lens settling. */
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
		for (tries = 0; tries < 200; tries++) {
			if (ioctl(vid_fd, VIDIOC_DQBUF, &buf) == 0)
				break;
			if (errno != EAGAIN)
				return -1;
			usleep(10000);
		}
		if (tries == 200)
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

int main(int argc, char **argv)
{
	const struct cam_profile *prof = &profiles[0];
	int min_pos = 0, max_pos = 511, step = 32, settle_ms = 35;
	int exposure = -1, gain = -1;
	unsigned int bufcount = 4, discard = 2;
	const char *out_best = NULL;
	char *s5k_path = NULL, *csis_path = NULL, *vid_path = NULL;
	char *media_path = NULL, *lens_path = NULL;
	char sensor_entity[256] = "", lens_entity[256] = "";
	char csis_subdev[64], bus_info[64];
	int s5k_fd = -1, csis_fd = -1, vid_fd = -1, lens_fd = -1;
	struct mmap_buf bufs[8];
	struct v4l2_format fmt;
	struct v4l2_requestbuffers req;
	struct v4l2_queryctrl qctrl;
	struct v4l2_control ctrl;
	enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	bool streaming = false;
	int best_pos = -1;
	double best_lap = -1.0, min_lap = 1e30;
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
			fprintf(stderr, "usage: %s [s5k2l4|s5k3m3|s5k3j1] [--min N] [--max N] [--step N] [--settle-ms N] [--exposure N] [--gain N] [--out-best FILE]\n",
				argv[0]);
			return 1;
		}
	}

	if (exposure < 0)
		exposure = prof->default_exposure;
	if (gain < 0)
		gain = prof->default_gain;
	if (step < 1)
		step = 1;

	snprintf(csis_subdev, sizeof(csis_subdev), "csis-%s", prof->csis_dev);
	snprintf(bus_info, sizeof(bus_info), "platform:%s", prof->csis_dev);

	s5k_path = find_v4l_dev("v4l-subdev", prof->sensor_prefix, false, NULL,
				sensor_entity, sizeof(sensor_entity));
	csis_path = find_v4l_dev("v4l-subdev", csis_subdev, true, prof->csis_dev, NULL, 0);
	vid_path = find_v4l_dev("video", "exynos9820-csis capture", true, prof->csis_dev, NULL, 0);
	media_path = find_media_dev(bus_info);
	if (!s5k_path || !csis_path || !vid_path || !media_path) {
		fprintf(stderr, "missing V4L2/media devices for %s\n", prof->name);
		goto out;
	}

	lens_path = find_lens_dev_for_sensor(media_path, sensor_entity, csis_subdev,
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

	ctrl.id = V4L2_CID_EXPOSURE;
	ctrl.value = exposure;
	ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl);
	ctrl.id = V4L2_CID_ANALOGUE_GAIN;
	ctrl.value = gain;
	ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl);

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

	for (pos = min_pos; pos <= max_pos; pos += step) {
		void *frame_ptr = NULL;
		size_t frame_bytes = 0;
		double mean = 0.0, lap_var = 0.0, tenengrad = 0.0;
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

		idx = grab_settled_frame(vid_fd, bufs, bufcount, discard, &frame_ptr, &frame_bytes);
		if (idx < 0) {
			fprintf(stderr, "frame capture failed at pos=%d\n", pos);
			goto out;
		}

		score_frame_roi((const uint16_t *)frame_ptr, fmt.fmt.pix.width, fmt.fmt.pix.height,
				fmt.fmt.pix.bytesperline / 2, &mean, &lap_var, &tenengrad);

		memset(&qbuf, 0, sizeof(qbuf));
		qbuf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		qbuf.memory = V4L2_MEMORY_MMAP;
		qbuf.index = (unsigned int)idx;
		if (ioctl(vid_fd, VIDIOC_QBUF, &qbuf) < 0)
			goto out;

		printf("pos=%3d mean=%.3f laplacian_var=%.3f tenengrad=%.3f\n",
		       pos, mean, lap_var, tenengrad);
		fflush(stdout);

		if (lap_var > best_lap) {
			best_lap = lap_var;
			best_pos = pos;
		}
		if (lap_var < min_lap)
			min_lap = lap_var;
	}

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
			idx = grab_settled_frame(vid_fd, bufs, bufcount, discard, &frame_ptr, &frame_bytes);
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
