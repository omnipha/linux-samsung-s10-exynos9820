// SPDX-License-Identifier: GPL-2.0-only
/*
 * V4L2 M2M hardware JPEG encode + decode verification for Exynos9820 SMFC
 * (auto-discovers exynos-smfc /dev/video*, or accepts a device path argument).
 */

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static int xioctl(int fd, unsigned long req, void *arg)
{
	int r;

	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static double now_sec(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int find_smfc_dev(char *out_path, size_t out_sz)
{
	struct v4l2_capability cap;
	char path[32];

	for (int i = 0; i < 64; i++) {
		int fd;

		snprintf(path, sizeof(path), "/dev/video%d", i);
		fd = open(path, O_RDWR);
		if (fd < 0)
			continue;

		memset(&cap, 0, sizeof(cap));
		if (xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0 &&
		    strcmp((const char *)cap.driver, "exynos-smfc") == 0) {
			snprintf(out_path, out_sz, "%s", path);
			close(fd);
			return 0;
		}
		close(fd);
	}
	return -1;
}

static void fill_yuyv_bars(uint8_t *buf, int w, int h, int shift)
{
	static const uint8_t y_bars[4] = { 235, 160, 90, 32 };
	static const uint8_t u_bars[4] = { 80, 180, 80, 180 };
	static const uint8_t v_bars[4] = { 80, 80, 180, 180 };
	int bar_w = w / 4;

	for (int r = 0; r < h; r++) {
		uint8_t *row = buf + (size_t)r * w * 2;

		for (int c = 0; c < w; c += 2) {
			int bar = ((c + shift) / bar_w) & 3;

			row[c * 2 + 0] = y_bars[bar];
			row[c * 2 + 1] = u_bars[bar];
			row[c * 2 + 2] = y_bars[bar];
			row[c * 2 + 3] = v_bars[bar];
		}
	}
}

static void fill_nv12m_bars(uint8_t *y, uint8_t *uv, int w, int h, int shift)
{
	static const uint8_t y_bars[4] = { 235, 160, 90, 32 };
	int bar_w = w / 4;

	for (int r = 0; r < h; r++) {
		uint8_t *row = y + (size_t)r * w;

		for (int c = 0; c < w; c++) {
			int bar = ((c + shift) / bar_w) & 3;

			row[c] = y_bars[bar];
		}
	}
	for (int r = 0; r < h / 2; r++) {
		uint8_t *row = uv + (size_t)r * w;

		for (int c = 0; c < w; c += 2) {
			int bar = ((c + shift) / bar_w) & 3;

			row[c] = (bar & 1) ? 180 : 80;
			row[c + 1] = (bar & 2) ? 180 : 80;
		}
	}
}

static int verify_jpeg_stream(const uint8_t *jpg, size_t len)
{
	int has_sof0 = 0, has_sos = 0;

	if (len < 128) {
		fprintf(stderr, "JPEG too small: %zu bytes\n", len);
		return -1;
	}
	if (jpg[0] != 0xff || jpg[1] != 0xd8) {
		fprintf(stderr, "Missing SOI marker: %02x %02x\n", jpg[0], jpg[1]);
		return -1;
	}
	if (jpg[len - 2] != 0xff || jpg[len - 1] != 0xd9) {
		fprintf(stderr, "Missing EOI marker at tail (%zu): %02x %02x\n",
			len, jpg[len - 2], jpg[len - 1]);
		return -1;
	}
	for (size_t i = 2; i + 1 < len - 2; i++) {
		if (jpg[i] == 0xff) {
			if (jpg[i + 1] == 0xc0)
				has_sof0 = 1;
			if (jpg[i + 1] == 0xda)
				has_sos = 1;
		}
	}
	if (!has_sof0 || !has_sos) {
		fprintf(stderr, "Missing JPEG markers: sof0=%d sos=%d\n",
			has_sof0, has_sos);
		return -1;
	}
	return 0;
}

static int verify_bars_yuyv(const uint8_t *buf, int w, int h, int shift)
{
	static const uint8_t y_bars[4] = { 235, 160, 90, 32 };
	int bar_w = w / 4;
	const uint8_t *row = buf + (size_t)(h / 2) * w * 2;

	for (int b = 0; b < 4; b++) {
		int x = b * bar_w + bar_w / 2;
		int bar = ((x + shift) / bar_w) & 3;
		uint8_t got = row[x * 2];
		int diff = abs((int)got - (int)y_bars[bar]);

		if (diff > 15) {
			fprintf(stderr,
				"YUYV bar %d mismatch at x=%d: got=%u exp=%u\n",
				b, x, got, y_bars[bar]);
			return -1;
		}
	}
	return 0;
}

static int verify_bars_y(const uint8_t *y, int w, int h, int shift)
{
	static const uint8_t y_bars[4] = { 235, 160, 90, 32 };
	int bar_w = w / 4;
	const uint8_t *row = y + (size_t)(h / 2) * w;

	for (int b = 0; b < 4; b++) {
		int x = b * bar_w + bar_w / 2;
		int bar = ((x + shift) / bar_w) & 3;
		uint8_t got = row[x];
		int diff = abs((int)got - (int)y_bars[bar]);

		if (diff > 15) {
			fprintf(stderr,
				"Y bar %d mismatch at x=%d: got=%u exp=%u\n",
				b, x, got, y_bars[bar]);
			return -1;
		}
	}
	return 0;
}

static int wait_poll(int fd)
{
	struct pollfd pfd = { .fd = fd, .events = POLLIN | POLLOUT | POLLERR };
	int r = poll(&pfd, 1, 3000);

	if (r <= 0 || (pfd.revents & POLLERR)) {
		fprintf(stderr, "poll failed: r=%d revents=0x%x\n", r, pfd.revents);
		return -1;
	}
	return 0;
}

static int test_roundtrip_yuyv(const char *devpath, int w, int h, int iters)
{
	int fd = open(devpath, O_RDWR);
	struct v4l2_format fmt;
	struct v4l2_requestbuffers req;
	struct v4l2_buffer buf;
	struct v4l2_control ctrl;
	uint8_t *raw_in = NULL, *jpg_out = NULL;
	uint32_t raw_sz, jpg_sz;
	uint8_t *saved_jpg = NULL;
	size_t saved_jpg_len = 0;
	enum v4l2_buf_type type;
	double t0;

	if (fd < 0) {
		perror("open encode");
		return -1;
	}

	ctrl.id = V4L2_CID_JPEG_COMPRESSION_QUALITY;
	ctrl.value = 95;
	if (xioctl(fd, VIDIOC_S_CTRL, &ctrl) < 0) {
		perror("S_CTRL quality");
		close(fd);
		return -1;
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	fmt.fmt.pix.width = w;
	fmt.fmt.pix.height = h;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
	if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		perror("S_FMT OUTPUT YUYV");
		close(fd);
		return -1;
	}
	raw_sz = fmt.fmt.pix.sizeimage;

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width = w;
	fmt.fmt.pix.height = h;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_JPEG;
	if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		perror("S_FMT CAPTURE JPEG");
		close(fd);
		return -1;
	}
	jpg_sz = fmt.fmt.pix.sizeimage;

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		perror("REQBUFS OUTPUT");
		close(fd);
		return -1;
	}

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
		perror("QUERYBUF OUTPUT");
		close(fd);
		return -1;
	}
	raw_in = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED,
		      fd, buf.m.offset);
	if (raw_in == MAP_FAILED) {
		perror("mmap OUTPUT");
		close(fd);
		return -1;
	}
	uint32_t raw_map_len = buf.length;

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		perror("REQBUFS CAPTURE");
		close(fd);
		return -1;
	}

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
		perror("QUERYBUF CAPTURE");
		close(fd);
		return -1;
	}
	jpg_out = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED,
		       fd, buf.m.offset);
	if (jpg_out == MAP_FAILED) {
		perror("mmap CAPTURE");
		close(fd);
		return -1;
	}
	uint32_t jpg_map_len = buf.length;

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
		perror("STREAMON OUTPUT");
		close(fd);
		return -1;
	}
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
		perror("STREAMON CAPTURE");
		close(fd);
		return -1;
	}

	t0 = now_sec();
	for (int i = 0; i < iters; i++) {
		fill_yuyv_bars(raw_in, w, h, i * 16);

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = 0;
		buf.bytesused = raw_sz;
		if (xioctl(fd, VIDIOC_QBUF, &buf) < 0) {
			perror("QBUF enc OUTPUT");
			close(fd);
			return -1;
		}

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = 0;
		if (xioctl(fd, VIDIOC_QBUF, &buf) < 0) {
			perror("QBUF enc CAPTURE");
			close(fd);
			return -1;
		}

		if (wait_poll(fd) < 0) {
			close(fd);
			return -1;
		}

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
		buf.memory = V4L2_MEMORY_MMAP;
		if (xioctl(fd, VIDIOC_DQBUF, &buf) < 0) {
			perror("DQBUF enc OUTPUT");
			close(fd);
			return -1;
		}

		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		if (xioctl(fd, VIDIOC_DQBUF, &buf) < 0) {
			perror("DQBUF enc CAPTURE");
			close(fd);
			return -1;
		}

		if (verify_jpeg_stream(jpg_out, buf.bytesused) < 0) {
			close(fd);
			return -1;
		}

		if (i == iters - 1) {
			saved_jpg_len = buf.bytesused;
			saved_jpg = malloc(saved_jpg_len);
			if (!saved_jpg) {
				close(fd);
				return -1;
			}
			memcpy(saved_jpg, jpg_out, saved_jpg_len);
		}
	}
	double enc_dt = now_sec() - t0;

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	munmap(raw_in, raw_map_len);
	munmap(jpg_out, jpg_map_len);
	close(fd);

	printf("SMFC ENCODE YUYV %dx%d x%d OK: last=%zu bytes (cap=%u), %.2f ms/frame\n",
	       w, h, iters, saved_jpg_len, jpg_sz, (enc_dt * 1000.0) / iters);

	/* Decode the saved JPEG back to YUYV */
	fd = open(devpath, O_RDWR);
	if (fd < 0) {
		free(saved_jpg);
		perror("open decode");
		return -1;
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	fmt.fmt.pix.width = w;
	fmt.fmt.pix.height = h;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_JPEG;
	if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		free(saved_jpg);
		perror("S_FMT dec OUTPUT JPEG");
		close(fd);
		return -1;
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width = w;
	fmt.fmt.pix.height = h;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
	if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		free(saved_jpg);
		perror("S_FMT dec CAPTURE YUYV");
		close(fd);
		return -1;
	}

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		free(saved_jpg);
		perror("REQBUFS dec OUTPUT");
		close(fd);
		return -1;
	}
	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
		free(saved_jpg);
		perror("QUERYBUF dec OUTPUT");
		close(fd);
		return -1;
	}
	uint8_t *dec_in = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED,
			       fd, buf.m.offset);
	uint32_t dec_in_len = buf.length;

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		free(saved_jpg);
		perror("REQBUFS dec CAPTURE");
		close(fd);
		return -1;
	}
	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
		free(saved_jpg);
		perror("QUERYBUF dec CAPTURE");
		close(fd);
		return -1;
	}
	uint8_t *dec_out = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED,
				fd, buf.m.offset);
	uint32_t dec_out_len = buf.length;

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	xioctl(fd, VIDIOC_STREAMON, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	xioctl(fd, VIDIOC_STREAMON, &type);

	memcpy(dec_in, saved_jpg, saved_jpg_len);
	t0 = now_sec();

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	buf.bytesused = (uint32_t)saved_jpg_len;
	if (xioctl(fd, VIDIOC_QBUF, &buf) < 0) {
		free(saved_jpg);
		perror("QBUF dec OUTPUT");
		close(fd);
		return -1;
	}

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	if (xioctl(fd, VIDIOC_QBUF, &buf) < 0) {
		free(saved_jpg);
		perror("QBUF dec CAPTURE");
		close(fd);
		return -1;
	}

	if (wait_poll(fd) < 0) {
		free(saved_jpg);
		close(fd);
		return -1;
	}

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	buf.memory = V4L2_MEMORY_MMAP;
	xioctl(fd, VIDIOC_DQBUF, &buf);

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf.memory = V4L2_MEMORY_MMAP;
	xioctl(fd, VIDIOC_DQBUF, &buf);

	double dec_dt = now_sec() - t0;
	int rc = verify_bars_yuyv(dec_out, w, h, (iters - 1) * 16);

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	munmap(dec_in, dec_in_len);
	munmap(dec_out, dec_out_len);
	close(fd);
	free(saved_jpg);

	if (rc == 0)
		printf("SMFC DECODE JPEG->YUYV %dx%d OK: %.2f ms\n",
		       w, h, dec_dt * 1000.0);
	return rc;
}

static int test_roundtrip_nv12m(const char *devpath, int w, int h)
{
	int fd = open(devpath, O_RDWR);
	struct v4l2_format fmt;
	struct v4l2_requestbuffers req;
	struct v4l2_buffer buf;
	struct v4l2_plane planes[VIDEO_MAX_PLANES];
	struct v4l2_control ctrl;
	uint8_t *y_ptr, *uv_ptr, *jpg_ptr;
	uint32_t y_len, uv_len, jpg_map_len;
	enum v4l2_buf_type type;

	if (fd < 0) {
		perror("open nv12m");
		return -1;
	}

	ctrl.id = V4L2_CID_JPEG_CHROMA_SUBSAMPLING;
	ctrl.value = V4L2_JPEG_CHROMA_SUBSAMPLING_420;
	xioctl(fd, VIDIOC_S_CTRL, &ctrl);

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	fmt.fmt.pix_mp.width = w;
	fmt.fmt.pix_mp.height = h;
	fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12M;
	fmt.fmt.pix_mp.num_planes = 2;
	if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		perror("S_FMT OUTPUT NV12M");
		close(fd);
		return -1;
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	fmt.fmt.pix_mp.width = w;
	fmt.fmt.pix_mp.height = h;
	fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_JPEG;
	fmt.fmt.pix_mp.num_planes = 1;
	if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		perror("S_FMT CAPTURE JPEG mplane");
		close(fd);
		return -1;
	}

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		perror("REQBUFS OUTPUT_MPLANE");
		close(fd);
		return -1;
	}
	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	buf.length = 2;
	buf.m.planes = planes;
	if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
		perror("QUERYBUF OUTPUT_MPLANE");
		close(fd);
		return -1;
	}
	y_len = planes[0].length;
	uv_len = planes[1].length;
	y_ptr = mmap(NULL, y_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		     fd, planes[0].m.mem_offset);
	uv_ptr = mmap(NULL, uv_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		      fd, planes[1].m.mem_offset);

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	req.memory = V4L2_MEMORY_MMAP;
	if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
		perror("REQBUFS CAPTURE_MPLANE");
		close(fd);
		return -1;
	}
	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	buf.length = 1;
	buf.m.planes = planes;
	if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
		perror("QUERYBUF CAPTURE_MPLANE");
		close(fd);
		return -1;
	}
	jpg_map_len = planes[0].length;
	jpg_ptr = mmap(NULL, jpg_map_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		       fd, planes[0].m.mem_offset);

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	xioctl(fd, VIDIOC_STREAMON, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	xioctl(fd, VIDIOC_STREAMON, &type);

	fill_nv12m_bars(y_ptr, uv_ptr, w, h, 0);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	buf.length = 2;
	buf.m.planes = planes;
	planes[0].bytesused = (uint32_t)w * h;
	planes[1].bytesused = (uint32_t)w * h / 2;
	xioctl(fd, VIDIOC_QBUF, &buf);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.index = 0;
	buf.length = 1;
	buf.m.planes = planes;
	xioctl(fd, VIDIOC_QBUF, &buf);

	if (wait_poll(fd) < 0) {
		close(fd);
		return -1;
	}

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.length = 2;
	buf.m.planes = planes;
	xioctl(fd, VIDIOC_DQBUF, &buf);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.length = 1;
	buf.m.planes = planes;
	xioctl(fd, VIDIOC_DQBUF, &buf);

	size_t jpg_len = planes[0].bytesused;
	int rc = verify_jpeg_stream(jpg_ptr, jpg_len);
	uint8_t *saved_jpg = NULL;

	if (rc == 0) {
		saved_jpg = malloc(jpg_len);
		if (saved_jpg)
			memcpy(saved_jpg, jpg_ptr, jpg_len);
	}

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	munmap(y_ptr, y_len);
	munmap(uv_ptr, uv_len);
	munmap(jpg_ptr, jpg_map_len);
	close(fd);

	if (rc < 0 || !saved_jpg) {
		free(saved_jpg);
		return -1;
	}
	printf("SMFC ENCODE NV12M %dx%d OK: %zu bytes\n", w, h, jpg_len);

	/* Decode saved JPEG to NV12M */
	fd = open(devpath, O_RDWR);
	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	fmt.fmt.pix_mp.width = w;
	fmt.fmt.pix_mp.height = h;
	fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_JPEG;
	fmt.fmt.pix_mp.num_planes = 1;
	xioctl(fd, VIDIOC_S_FMT, &fmt);

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	fmt.fmt.pix_mp.width = w;
	fmt.fmt.pix_mp.height = h;
	fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12M;
	fmt.fmt.pix_mp.num_planes = 2;
	xioctl(fd, VIDIOC_S_FMT, &fmt);

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	req.memory = V4L2_MEMORY_MMAP;
	xioctl(fd, VIDIOC_REQBUFS, &req);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.length = 1;
	buf.m.planes = planes;
	xioctl(fd, VIDIOC_QUERYBUF, &buf);
	jpg_map_len = planes[0].length;
	jpg_ptr = mmap(NULL, jpg_map_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		       fd, planes[0].m.mem_offset);

	memset(&req, 0, sizeof(req));
	req.count = 1;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	req.memory = V4L2_MEMORY_MMAP;
	xioctl(fd, VIDIOC_REQBUFS, &req);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.length = 2;
	buf.m.planes = planes;
	xioctl(fd, VIDIOC_QUERYBUF, &buf);
	y_len = planes[0].length;
	uv_len = planes[1].length;
	y_ptr = mmap(NULL, y_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		     fd, planes[0].m.mem_offset);
	uv_ptr = mmap(NULL, uv_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		      fd, planes[1].m.mem_offset);

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	xioctl(fd, VIDIOC_STREAMON, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	xioctl(fd, VIDIOC_STREAMON, &type);

	memcpy(jpg_ptr, saved_jpg, jpg_len);
	free(saved_jpg);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.length = 1;
	buf.m.planes = planes;
	planes[0].bytesused = (uint32_t)jpg_len;
	xioctl(fd, VIDIOC_QBUF, &buf);

	memset(&buf, 0, sizeof(buf));
	memset(planes, 0, sizeof(planes));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	buf.memory = V4L2_MEMORY_MMAP;
	buf.length = 2;
	buf.m.planes = planes;
	xioctl(fd, VIDIOC_QBUF, &buf);

	rc = wait_poll(fd);
	if (rc == 0) {
		memset(&buf, 0, sizeof(buf));
		memset(planes, 0, sizeof(planes));
		buf.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.length = 1;
		buf.m.planes = planes;
		xioctl(fd, VIDIOC_DQBUF, &buf);

		memset(&buf, 0, sizeof(buf));
		memset(planes, 0, sizeof(planes));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.length = 2;
		buf.m.planes = planes;
		xioctl(fd, VIDIOC_DQBUF, &buf);

		rc = verify_bars_y(y_ptr, w, h, 0);
	}

	type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	xioctl(fd, VIDIOC_STREAMOFF, &type);
	munmap(jpg_ptr, jpg_map_len);
	munmap(y_ptr, y_len);
	munmap(uv_ptr, uv_len);
	close(fd);

	if (rc == 0)
		printf("SMFC DECODE JPEG->NV12M %dx%d OK\n", w, h);
	return rc;
}

int main(int argc, char **argv)
{
	char devpath[64];

	if (argc > 1) {
		snprintf(devpath, sizeof(devpath), "%s", argv[1]);
	} else if (find_smfc_dev(devpath, sizeof(devpath)) < 0) {
		fprintf(stderr, "No exynos-smfc /dev/video* node found\n");
		return 1;
	}

	printf("Using SMFC device: %s\n", devpath);
	if (test_roundtrip_yuyv(devpath, 640, 480, 20) < 0)
		return 1;
	if (test_roundtrip_nv12m(devpath, 1280, 720) < 0)
		return 1;

	printf("SMFC_TEST_PASS\n");
	return 0;
}
