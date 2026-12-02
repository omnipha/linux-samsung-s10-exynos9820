// SPDX-License-Identifier: GPL-2.0
/*
 * Capture one raw frame from the front S5K3J1 sensor on beyond2lte.
 *
 * Unlike s5k2l4-capture (which assumed a single CSIS instance), beyond2lte
 * exposes both CSIS0 (17030000.camera-csis, rear main S5K2L4) and CSIS2
 * (17050000.camera-csis, front S5K3J1, later shared with tele S5K3M3 via
 * camera-subcam-mux).  This helper therefore matches:
 *   - media device with bus_info "platform:17050000.camera-csis"
 *   - sensor subdev named "s5k3j1 <bus>-<addr>"
 *   - receiver subdev named "csis-17050000.camera-csis"
 *   - capture video node named "exynos9820-csis capture" bound to
 *     17050000.camera-csis (verified via sysfs device symlink and QUERYCAP)
 *
 * It also checks the media graph entities and ensures the s5k3j1 -> CSIS2
 * link is enabled (supporting both single-sensor immutable links and
 * selectable muxed links once a second sensor shares CSIS2).
 *
 * Default resolution is 1824x1368 (4 x 4.76 MiB + 4.76 MiB CSIS scratch =
 * 23.8 MiB CMA); full 3648x2736 requires ~95.2 MiB and exceeds the 60 MiB
 * CMA pool.  Pass --check-only (or S5K3J1_CHECK_ONLY=1) to verify nodes,
 * media entities/links, formats and controls without streaming.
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
#include <sys/stat.h>
#include <unistd.h>

/* ---------------------------------------------------------- SHA-256 ---- */

struct sha256_ctx {
	uint32_t state[8];
	uint64_t bits;
	uint8_t buf[64];
	size_t buflen;
};

static const uint32_t sha256_k[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
	0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
	0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
	0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
	0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
	0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
	0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
	0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
	0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(struct sha256_ctx *c, const uint8_t *p)
{
	uint32_t w[64], a, b, cc, d, e, f, g, h, t1, t2;
	int i;

	for (i = 0; i < 16; i++)
		w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
		       ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
	for (i = 16; i < 64; i++) {
		uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
		uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);

		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}

	a = c->state[0]; b = c->state[1]; cc = c->state[2]; d = c->state[3];
	e = c->state[4]; f = c->state[5]; g = c->state[6]; h = c->state[7];

	for (i = 0; i < 64; i++) {
		uint32_t S1 = ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25);
		uint32_t ch = (e & f) ^ (~e & g);
		uint32_t S0 = ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22);
		uint32_t maj = (a & b) ^ (a & cc) ^ (b & cc);

		t1 = h + S1 + ch + sha256_k[i] + w[i];
		t2 = S0 + maj;
		h = g; g = f; f = e; e = d + t1;
		d = cc; cc = b; b = a; a = t1 + t2;
	}

	c->state[0] += a; c->state[1] += b; c->state[2] += cc; c->state[3] += d;
	c->state[4] += e; c->state[5] += f; c->state[6] += g; c->state[7] += h;
}

static void sha256_init(struct sha256_ctx *c)
{
	c->state[0] = 0x6a09e667; c->state[1] = 0xbb67ae85;
	c->state[2] = 0x3c6ef372; c->state[3] = 0xa54ff53a;
	c->state[4] = 0x510e527f; c->state[5] = 0x9b05688c;
	c->state[6] = 0x1f83d9ab; c->state[7] = 0x5be0cd19;
	c->bits = 0;
	c->buflen = 0;
}

static void sha256_update(struct sha256_ctx *c, const void *data, size_t len)
{
	const uint8_t *p = data;

	c->bits += (uint64_t)len * 8;
	while (len) {
		size_t n = 64 - c->buflen;

		if (n > len)
			n = len;
		memcpy(c->buf + c->buflen, p, n);
		c->buflen += n;
		p += n;
		len -= n;
		if (c->buflen == 64) {
			sha256_block(c, c->buf);
			c->buflen = 0;
		}
	}
}

static void sha256_final(struct sha256_ctx *c, uint8_t out[32])
{
	uint64_t bits = c->bits;
	uint8_t pad = 0x80;
	uint8_t zero = 0;
	uint8_t len[8];
	int i;

	sha256_update(c, &pad, 1);
	while (c->buflen != 56)
		sha256_update(c, &zero, 1);
	for (i = 0; i < 8; i++)
		len[i] = (uint8_t)(bits >> (56 - 8 * i));
	sha256_update(c, len, 8);
	for (i = 0; i < 8; i++) {
		out[i * 4] = (uint8_t)(c->state[i] >> 24);
		out[i * 4 + 1] = (uint8_t)(c->state[i] >> 16);
		out[i * 4 + 2] = (uint8_t)(c->state[i] >> 8);
		out[i * 4 + 3] = (uint8_t)c->state[i];
	}
}

/* ------------------------------------------------------- device lookup -- */

static bool sysfs_dev_matches(const char *node_name, const char *want_dev)
{
	char linkpath[512], resolved[PATH_MAX];
	const char *base;

	if (!want_dev)
		return true;
	snprintf(linkpath, sizeof(linkpath),
		 "/sys/class/video4linux/%s/device", node_name);
	if (!realpath(linkpath, resolved))
		return false;
	base = strrchr(resolved, '/');
	base = base ? base + 1 : resolved;
	return strcmp(base, want_dev) == 0;
}

/*
 * Locate a /dev/<node> entry under /sys/class/video4linux whose node name
 * begins with @node_prefix, whose sysfs name matches @name_prefix (exact match
 * when @exact is true, prefix match otherwise), and whose backing device
 * matches @want_dev when non-NULL.
 */
static char *find_v4l_dev(const char *node_prefix, const char *name_prefix,
			  bool exact, const char *want_dev,
			  char *found_name, size_t found_name_len)
{
	DIR *d = opendir("/sys/class/video4linux");
	struct dirent *de;

	if (!d)
		return NULL;
	while ((de = readdir(d))) {
		char namefile[512], name[256];
		FILE *f;
		size_t len;
		bool match;

		if (de->d_name[0] == '.')
			continue;
		if (node_prefix &&
		    strncmp(de->d_name, node_prefix, strlen(node_prefix)) != 0)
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

		if (exact)
			match = strcmp(name, name_prefix) == 0;
		else
			match = strncmp(name, name_prefix, strlen(name_prefix)) == 0;
		if (!match)
			continue;
		if (!sysfs_dev_matches(de->d_name, want_dev))
			continue;

		if (found_name && found_name_len) {
			snprintf(found_name, found_name_len, "%s", name);
		}
		{
			char path[256];

			snprintf(path, sizeof(path), "/dev/%s", de->d_name);
			closedir(d);
			return strdup(path);
		}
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

		if (strncmp(de->d_name, "media", 5) != 0)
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

/*
 * Verify that the CSIS2 media graph contains the s5k3j1 sensor, the CSIS2
 * receiver subdev, and the capture node, and ensure the s5k3j1 -> CSIS2 link
 * is enabled (disabling any competing muxed sensor link if present).
 */
static int verify_and_setup_media(const char *media_path,
				  const char *sensor_name,
				  const char *csis_name,
				  const char *cap_name)
{
	struct media_entity_desc ent, sensor_ent, csis_ent;
	bool have_sensor = false, have_csis = false, have_cap = false;
	struct media_links_enum lenum;
	struct media_pad_desc *pads = NULL;
	struct media_link_desc *links = NULL;
	int fd, ret = 0;
	unsigned int i;

	fd = open(media_path, O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "open %s: %s\n", media_path, strerror(errno));
		return -1;
	}

	memset(&ent, 0, sizeof(ent));
	ent.id = MEDIA_ENT_ID_FLAG_NEXT;
	while (ioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
		fprintf(stderr, "  media entity %u: \"%s\" (pads=%u links=%u)\n",
			ent.id, ent.name, ent.pads, ent.links);
		if (strcmp(ent.name, sensor_name) == 0) {
			sensor_ent = ent;
			have_sensor = true;
		} else if (strcmp(ent.name, csis_name) == 0) {
			csis_ent = ent;
			have_csis = true;
		} else if (strcmp(ent.name, cap_name) == 0) {
			have_cap = true;
		}
		ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
	}

	if (!have_sensor || !have_csis || !have_cap) {
		fprintf(stderr,
			"media graph incomplete on %s (sensor=%d csis=%d capture=%d)\n",
			media_path, have_sensor, have_csis, have_cap);
		close(fd);
		return -1;
	}

	/* Inspect outgoing links from the sensor to verify/enable sensor -> CSIS2 */
	if (sensor_ent.pads)
		pads = calloc(sensor_ent.pads, sizeof(*pads));
	if (sensor_ent.links)
		links = calloc(sensor_ent.links, sizeof(*links));
	if ((sensor_ent.pads && !pads) || (sensor_ent.links && !links)) {
		ret = -1;
		goto out;
	}

	memset(&lenum, 0, sizeof(lenum));
	lenum.entity = sensor_ent.id;
	lenum.pads = pads;
	lenum.links = links;
	if (ioctl(fd, MEDIA_IOC_ENUM_LINKS, &lenum) < 0) {
		fprintf(stderr, "MEDIA_IOC_ENUM_LINKS(sensor): %s\n", strerror(errno));
		ret = -1;
		goto out;
	}

	for (i = 0; i < sensor_ent.links; i++) {
		struct media_link_desc *l = &links[i];

		if (l->sink.entity != csis_ent.id)
			continue;
		if (l->flags & MEDIA_LNK_FL_ENABLED) {
			fprintf(stderr, "  media link \"%s\":%u -> \"%s\":%u already enabled%s\n",
				sensor_ent.name, l->source.index,
				csis_ent.name, l->sink.index,
				(l->flags & MEDIA_LNK_FL_IMMUTABLE) ? " (immutable)" : "");
			goto out;
		}

		/*
		 * Selectable multi-sensor CSIS2 link: disable any other active
		 * source entity feeding CSIS2 sink pad 0 before enabling s5k3j1.
		 */
		memset(&ent, 0, sizeof(ent));
		ent.id = MEDIA_ENT_ID_FLAG_NEXT;
		while (ioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
			if (ent.id != sensor_ent.id && ent.id != csis_ent.id &&
			    ent.links > 0) {
				struct media_pad_desc *opads = ent.pads ?
					calloc(ent.pads, sizeof(*opads)) : NULL;
				struct media_link_desc *olinks =
					calloc(ent.links, sizeof(*olinks));
				struct media_links_enum oenum;
				unsigned int j;

				if ((!ent.pads || opads) && olinks) {
					memset(&oenum, 0, sizeof(oenum));
					oenum.entity = ent.id;
					oenum.pads = opads;
					oenum.links = olinks;
					if (ioctl(fd, MEDIA_IOC_ENUM_LINKS, &oenum) == 0) {
						for (j = 0; j < ent.links; j++) {
							if (olinks[j].sink.entity == csis_ent.id &&
							    (olinks[j].flags & MEDIA_LNK_FL_ENABLED) &&
							    !(olinks[j].flags & MEDIA_LNK_FL_IMMUTABLE)) {
								olinks[j].flags &= ~MEDIA_LNK_FL_ENABLED;
								ioctl(fd, MEDIA_IOC_SETUP_LINK, &olinks[j]);
							}
						}
					}
				}
				free(opads);
				free(olinks);
			}
			ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
		}

		l->flags |= MEDIA_LNK_FL_ENABLED;
		if (ioctl(fd, MEDIA_IOC_SETUP_LINK, l) < 0) {
			fprintf(stderr, "MEDIA_IOC_SETUP_LINK(%s -> %s): %s\n",
				sensor_ent.name, csis_ent.name, strerror(errno));
			ret = -1;
			goto out;
		}
		fprintf(stderr, "  media link \"%s\":%u -> \"%s\":%u enabled\n",
			sensor_ent.name, l->source.index,
			csis_ent.name, l->sink.index);
		goto out;
	}

	fprintf(stderr, "no media link found from \"%s\" to \"%s\"\n",
		sensor_ent.name, csis_ent.name);
	ret = -1;

out:
	free(pads);
	free(links);
	close(fd);
	return ret;
}

/* ------------------------------------------------------------- capture -- */

struct buffer {
	void *start;
	size_t length;
};

static int set_pad_format(int fd, unsigned int pad, unsigned int width,
			  unsigned int height, unsigned int code)
{
	struct v4l2_subdev_format fmt;
	int ret;

	memset(&fmt, 0, sizeof(fmt));
	fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	fmt.pad = pad;
	fmt.format.width = width;
	fmt.format.height = height;
	fmt.format.code = code;
	ret = ioctl(fd, VIDIOC_SUBDEV_S_FMT, &fmt);
	if (ret < 0)
		return ret;
	fprintf(stderr, "  pad %u -> %ux%u code %#x\n", pad, fmt.format.width,
		fmt.format.height, fmt.format.code);
	return 0;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"usage: %s [--check-only] [outfile] [width height] [bufcount] [exposure] [gain]\n"
		"defaults: outfile=/root/s5k3j1-frame.raw width=1824 height=1368 bufcount=4\n"
		"env: S5K3J1_EXPOSURE, S5K3J1_GAIN, S5K3J1_SKIP, S5K3J1_CSIS_DEV, S5K3J1_CHECK_ONLY\n",
		prog);
}

int main(int argc, char **argv)
{
	const char *outfile = "/root/s5k3j1-frame.raw";
	const char *csis_dev = getenv("S5K3J1_CSIS_DEV");
	char csis_subdev_name[128], want_bus_info[128], sensor_entity[256];
	unsigned int want_w = 1824, want_h = 1368;
	unsigned int bufcount = 4;
	int want_exposure = -1, want_gain = -1;
	unsigned int skip_frames = 2;
	bool check_only = false;
	char *s5k_path = NULL, *csis_path = NULL, *vid_path = NULL, *media_path = NULL;
	int s5k_fd = -1, csis_fd = -1, vid_fd = -1, out_fd = -1;
	struct v4l2_capability cap;
	struct v4l2_format fmt;
	struct v4l2_requestbuffers req;
	struct v4l2_buffer buf;
	struct buffer *bufs = NULL;
	struct sha256_ctx sha;
	uint8_t digest[32];
	unsigned char *data = NULL;
	size_t size = 0;
	double sum = 0.0, var = 0.0;
	unsigned int i;
	int argi = 1, pos = 0, n, ret = 0;
	ssize_t w;
	const char *env_exp, *env_gain, *env_skip, *env_check;

	if (!csis_dev || !*csis_dev)
		csis_dev = "17050000.camera-csis";
	snprintf(csis_subdev_name, sizeof(csis_subdev_name), "csis-%s", csis_dev);
	snprintf(want_bus_info, sizeof(want_bus_info), "platform:%s", csis_dev);
	sensor_entity[0] = '\0';

	if ((env_check = getenv("S5K3J1_CHECK_ONLY")) != NULL && atoi(env_check) != 0)
		check_only = true;

	while (argi < argc && argv[argi][0] == '-') {
		if (strcmp(argv[argi], "--check-only") == 0) {
			check_only = true;
		} else if (strcmp(argv[argi], "-h") == 0 ||
			   strcmp(argv[argi], "--help") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[argi]);
			usage(argv[0]);
			return 1;
		}
		argi++;
	}

	pos = argc - argi;
	if (pos > 0)
		outfile = argv[argi];
	if (pos > 2) {
		want_w = (unsigned int)strtoul(argv[argi + 1], NULL, 0);
		want_h = (unsigned int)strtoul(argv[argi + 2], NULL, 0);
		if (!want_w || !want_h) {
			fprintf(stderr, "bad size %s %s\n", argv[argi + 1], argv[argi + 2]);
			return 1;
		}
	}
	if (pos > 3)
		bufcount = (unsigned int)strtoul(argv[argi + 3], NULL, 0);
	if (bufcount < 2)
		bufcount = 2;

	if (pos > 4)
		want_exposure = (int)strtol(argv[argi + 4], NULL, 0);
	else if ((env_exp = getenv("S5K3J1_EXPOSURE")) != NULL)
		want_exposure = (int)strtol(env_exp, NULL, 0);

	if (pos > 5)
		want_gain = (int)strtol(argv[argi + 5], NULL, 0);
	else if ((env_gain = getenv("S5K3J1_GAIN")) != NULL)
		want_gain = (int)strtol(env_gain, NULL, 0);

	if ((env_skip = getenv("S5K3J1_SKIP")) != NULL)
		skip_frames = (unsigned int)strtoul(env_skip, NULL, 0);

	fprintf(stderr, "s5k3j1 target=%s requested %ux%u with %u buffers%s\n",
		csis_dev, want_w, want_h, bufcount,
		check_only ? " (check-only)" : "");

	/* Allow up to 5 seconds for subdevs, media device and capture node to appear */
	for (n = 0; n < 10; n++) {
		if (!s5k_path)
			s5k_path = find_v4l_dev("v4l-subdev", "s5k3j1 ", false, NULL,
						sensor_entity, sizeof(sensor_entity));
		if (!csis_path)
			csis_path = find_v4l_dev("v4l-subdev", csis_subdev_name, true,
						 csis_dev, NULL, 0);
		if (!vid_path)
			vid_path = find_v4l_dev("video", "exynos9820-csis capture", true,
						csis_dev, NULL, 0);
		if (!media_path)
			media_path = find_media_dev(want_bus_info);
		if (s5k_path && csis_path && vid_path && media_path)
			break;
		if (n == 0)
			fprintf(stderr, "waiting for front camera v4l/media devices...\n");
		usleep(500000);
	}

	fprintf(stderr, "media:  %s (%s)\nsensor: %s (%s)\ncsis:   %s (%s)\ncapture:%s\n",
		media_path ? media_path : "(none)", want_bus_info,
		s5k_path ? s5k_path : "(none)",
		sensor_entity[0] ? sensor_entity : "s5k3j1",
		csis_path ? csis_path : "(none)", csis_subdev_name,
		vid_path ? vid_path : "(none)");
	if (!s5k_path || !csis_path || !vid_path || !media_path) {
		ret = 2;
		goto out;
	}

	fprintf(stderr, "checking media entities and link:\n");
	if (verify_and_setup_media(media_path, sensor_entity, csis_subdev_name,
				   "exynos9820-csis capture") < 0) {
		ret = 2;
		goto out;
	}

	s5k_fd = open(s5k_path, O_RDWR);
	csis_fd = open(csis_path, O_RDWR);
	if (s5k_fd < 0 || csis_fd < 0) {
		fprintf(stderr, "open subdev: %s\n", strerror(errno));
		ret = 2;
		goto out;
	}

	fprintf(stderr, "programming pad formats:\n");
	if (set_pad_format(s5k_fd, 0, want_w, want_h,
			   MEDIA_BUS_FMT_SGRBG10_1X10) < 0) {
		fprintf(stderr, "sensor S_FMT: %s\n", strerror(errno));
		ret = 3;
		goto out;
	}
	if (set_pad_format(csis_fd, 0, want_w, want_h,
			   MEDIA_BUS_FMT_SGRBG10_1X10) < 0)
		fprintf(stderr, "csis S_FMT: %s (continuing)\n", strerror(errno));

	/* Query and set sensor controls after format selection */
	{
		struct v4l2_queryctrl qctrl;
		struct v4l2_control ctrl;

		memset(&qctrl, 0, sizeof(qctrl));
		qctrl.id = V4L2_CID_EXPOSURE;
		if (ioctl(s5k_fd, VIDIOC_QUERYCTRL, &qctrl) == 0)
			fprintf(stderr, "sensor exposure range: [%d, %d] step %d default %d\n",
				qctrl.minimum, qctrl.maximum, qctrl.step, qctrl.default_value);

		memset(&qctrl, 0, sizeof(qctrl));
		qctrl.id = V4L2_CID_ANALOGUE_GAIN;
		if (ioctl(s5k_fd, VIDIOC_QUERYCTRL, &qctrl) == 0)
			fprintf(stderr, "sensor gain range: [%d, %d] step %d default %d\n",
				qctrl.minimum, qctrl.maximum, qctrl.step, qctrl.default_value);

		ctrl.id = V4L2_CID_EXPOSURE;
		if (ioctl(s5k_fd, VIDIOC_G_CTRL, &ctrl) == 0)
			fprintf(stderr, "sensor current exposure: %d\n", ctrl.value);
		ctrl.id = V4L2_CID_ANALOGUE_GAIN;
		if (ioctl(s5k_fd, VIDIOC_G_CTRL, &ctrl) == 0)
			fprintf(stderr, "sensor current gain: %d\n", ctrl.value);

		if (want_exposure >= 0) {
			ctrl.id = V4L2_CID_EXPOSURE;
			ctrl.value = want_exposure;
			if (ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl) < 0)
				fprintf(stderr, "set exposure %d: %s\n",
					want_exposure, strerror(errno));
			else
				fprintf(stderr, "sensor exposure set to: %d\n", want_exposure);
		}
		if (want_gain >= 0) {
			ctrl.id = V4L2_CID_ANALOGUE_GAIN;
			ctrl.value = want_gain;
			if (ioctl(s5k_fd, VIDIOC_S_CTRL, &ctrl) < 0)
				fprintf(stderr, "set gain %d: %s\n",
					want_gain, strerror(errno));
			else
				fprintf(stderr, "sensor gain set to: %d\n", want_gain);
		}

		ctrl.id = V4L2_CID_EXPOSURE;
		if (ioctl(s5k_fd, VIDIOC_G_CTRL, &ctrl) == 0)
			fprintf(stderr, "sensor verified exposure: %d\n", ctrl.value);
		ctrl.id = V4L2_CID_ANALOGUE_GAIN;
		if (ioctl(s5k_fd, VIDIOC_G_CTRL, &ctrl) == 0)
			fprintf(stderr, "sensor verified gain: %d\n", ctrl.value);
	}

	vid_fd = open(vid_path, O_RDWR | O_NONBLOCK);
	if (vid_fd < 0) {
		fprintf(stderr, "open %s: %s\n", vid_path, strerror(errno));
		ret = 4;
		goto out;
	}

	memset(&cap, 0, sizeof(cap));
	if (ioctl(vid_fd, VIDIOC_QUERYCAP, &cap) < 0) {
		fprintf(stderr, "QUERYCAP: %s\n", strerror(errno));
		ret = 5;
		goto out;
	}
	fprintf(stderr, "capture: %s (%s) bus=%s\n", cap.card, cap.driver, cap.bus_info);
	if (strcmp((const char *)cap.bus_info, want_bus_info) != 0) {
		fprintf(stderr, "bus_info mismatch: got \"%s\", want \"%s\"\n",
			cap.bus_info, want_bus_info);
		ret = 5;
		goto out;
	}

	memset(&fmt, 0, sizeof(fmt));
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width = want_w;
	fmt.fmt.pix.height = want_h;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_SGRBG10;
	fmt.fmt.pix.field = V4L2_FIELD_NONE;
	if (ioctl(vid_fd, VIDIOC_S_FMT, &fmt) < 0) {
		fprintf(stderr, "S_FMT: %s\n", strerror(errno));
		ret = 6;
		goto out;
	}
	fprintf(stderr, "capture fmt %ux%u fourcc %.4s size %u bpl %u\n",
		fmt.fmt.pix.width, fmt.fmt.pix.height,
		(char *)&fmt.fmt.pix.pixelformat, fmt.fmt.pix.sizeimage,
		fmt.fmt.pix.bytesperline);

	if (check_only) {
		printf("check_only=ok\n");
		printf("media=%s\n", media_path);
		printf("sensor=%s\n", s5k_path);
		printf("sensor_entity=%s\n", sensor_entity);
		printf("csis=%s\n", csis_path);
		printf("capture=%s\n", vid_path);
		printf("bus_info=%s\n", cap.bus_info);
		goto out;
	}

	memset(&req, 0, sizeof(req));
	req.count = bufcount;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;
	if (ioctl(vid_fd, VIDIOC_REQBUFS, &req) < 0) {
		fprintf(stderr, "REQBUFS: %s\n", strerror(errno));
		ret = 7;
		goto out;
	}
	if (req.count < 2) {
		fprintf(stderr, "not enough buffers: %u\n", req.count);
		ret = 8;
		goto out;
	}

	bufs = calloc(req.count, sizeof(*bufs));
	if (!bufs) {
		ret = 9;
		goto out;
	}
	for (i = 0; i < req.count; i++) {
		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = i;
		if (ioctl(vid_fd, VIDIOC_QUERYBUF, &buf) < 0) {
			fprintf(stderr, "QUERYBUF: %s\n", strerror(errno));
			ret = 10;
			goto out;
		}
		bufs[i].start = mmap(NULL, buf.length, PROT_READ | PROT_WRITE,
				     MAP_SHARED, vid_fd, buf.m.offset);
		if (bufs[i].start == MAP_FAILED) {
			fprintf(stderr, "mmap: %s\n", strerror(errno));
			ret = 11;
			goto out;
		}
		bufs[i].length = buf.length;
	}

	for (i = 0; i < req.count; i++) {
		memset(&buf, 0, sizeof(buf));
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = i;
		if (ioctl(vid_fd, VIDIOC_QBUF, &buf) < 0) {
			fprintf(stderr, "QBUF: %s\n", strerror(errno));
			ret = 12;
			goto out;
		}
	}

	{
		int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

		if (ioctl(vid_fd, VIDIOC_STREAMON, &type) < 0) {
			fprintf(stderr, "STREAMON: %s\n", strerror(errno));
			ret = 13;
			goto out;
		}
	}
	fprintf(stderr, "streaming, waiting for a frame\n");

	memset(&buf, 0, sizeof(buf));
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf.memory = V4L2_MEMORY_MMAP;
	for (n = 0; n < 150; n++) {
		if (ioctl(vid_fd, VIDIOC_DQBUF, &buf) < 0) {
			if (errno == EAGAIN) {
				usleep(100000);
				continue;
			}
			fprintf(stderr, "DQBUF: %s\n", strerror(errno));
			ret = 14;
			goto streamoff;
		}
		if (skip_frames > 0) {
			fprintf(stderr, "skipping warmup frame (index %u sequence %u, %u remaining)\n",
				buf.index, buf.sequence, skip_frames);
			if (ioctl(vid_fd, VIDIOC_QBUF, &buf) < 0) {
				fprintf(stderr, "QBUF warmup: %s\n", strerror(errno));
				ret = 12;
				goto streamoff;
			}
			skip_frames--;
			continue;
		}
		break;
	}
	if (n == 150) {
		fprintf(stderr, "no frame dequeued within 15 s\n");
		ret = 15;
		goto streamoff;
	}

	if (buf.index >= req.count || !bufs[buf.index].start ||
	    bufs[buf.index].start == MAP_FAILED) {
		fprintf(stderr, "invalid dequeued buffer index: %u\n", buf.index);
		ret = 16;
		goto streamoff;
	}

	size = buf.bytesused;
	if (size > bufs[buf.index].length)
		size = bufs[buf.index].length;
	if (size < 2) {
		fprintf(stderr, "empty or too small frame: %zu bytes\n", size);
		ret = 16;
		goto streamoff;
	}

	data = malloc(size);
	if (!data) {
		ret = 16;
		goto streamoff;
	}
	memcpy(data, bufs[buf.index].start, size);
	fprintf(stderr, "frame dequeued: index %u bytes %zu sequence %u\n",
		buf.index, size, buf.sequence);

	/* 10 bit samples, little endian, in 16 bit containers */
	{
		unsigned int nsamples = size / 2;
		double total = 0.0;
		unsigned int min_val = 1023, max_val = 0, count_gt70 = 0;
		unsigned int k;

		for (k = 0; k < nsamples; k++) {
			unsigned int v = (data[k * 2] | (data[k * 2 + 1] << 8)) & 0x3ff;

			total += v;
			if (v < min_val)
				min_val = v;
			if (v > max_val)
				max_val = v;
			if (v > 70)
				count_gt70++;
		}
		sum = total / nsamples;
		for (k = 0; k < nsamples; k++) {
			double d = ((data[k * 2] | (data[k * 2 + 1] << 8)) & 0x3ff) - sum;

			var += d * d;
		}
		var /= nsamples;
		fprintf(stderr, "samples %u min %u max %u mean %.3f std %.3f (>70: %.3f%%)\n",
			nsamples, min_val, max_val, sum, sqrt(var),
			(double)count_gt70 * 100.0 / nsamples);
		printf("frame_bytes=%zu\n", size);
		printf("frame_min_10bit=%u\n", min_val);
		printf("frame_max_10bit=%u\n", max_val);
		printf("frame_mean_10bit=%.3f\n", sum);
		printf("frame_std_10bit=%.3f\n", sqrt(var));
		printf("frame_gt70_pct=%.3f\n", (double)count_gt70 * 100.0 / nsamples);
	}

	sha256_init(&sha);
	sha256_update(&sha, data, size);
	sha256_final(&sha, digest);

	out_fd = open(outfile, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (out_fd < 0) {
		fprintf(stderr, "open %s: %s\n", outfile, strerror(errno));
		ret = 17;
		goto streamoff;
	}
	w = write(out_fd, data, size);
	close(out_fd);
	out_fd = -1;
	if (w < 0 || (size_t)w != size) {
		fprintf(stderr, "write: %s\n", strerror(errno));
		ret = 18;
		goto streamoff;
	}

	printf("sha256=");
	for (i = 0; i < 32; i++)
		printf("%02x", digest[i]);
	printf("\n");
	printf("file=%s\n", outfile);

streamoff:
	{
		int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

		ioctl(vid_fd, VIDIOC_STREAMOFF, &type);
	}

out:
	if (bufs) {
		for (i = 0; i < req.count; i++)
			if (bufs[i].start && bufs[i].start != MAP_FAILED)
				munmap(bufs[i].start, bufs[i].length);
		free(bufs);
	}
	free(data);
	free(media_path);
	free(s5k_path);
	free(csis_path);
	free(vid_path);
	if (out_fd >= 0)
		close(out_fd);
	if (vid_fd >= 0)
		close(vid_fd);
	if (s5k_fd >= 0)
		close(s5k_fd);
	if (csis_fd >= 0)
		close(csis_fd);
	return ret;
}
