// SPDX-License-Identifier: GPL-2.0
/*
 * The Sanbot Elf's camera for ordinary camera applications. The IMX219
 * gives raw Bayer only and the A83T has no ISP in mainline, so this does
 * the ISP's work in software and writes the result into a v4l2loopback
 * device ("Sanbot camera") that Cheese and the like capture from:
 *
 *  - the sensor, the MIPI CSI-2 receiver and the CSI bridge set to
 *    1640x1232 (the whole field of view, 2x2 binned) in 8 bit RGGB;
 *  - each 2x2 Bayer block one pixel (820x616): no demosaic artefacts, and
 *    cheap enough for the A7s;
 *  - the black level taken off, grey world white balance and an sRGB gamma
 *    curve;
 *  - auto exposure towards a mid grey mean: exposure first (vertical
 *    blanking lengthened for up to 1/15 s), then analogue, then digital
 *    gain. A change shows only some frames later (the sensor's own delay
 *    and the queued buffers), so after each one it waits that long before
 *    looking again; steering on every frame swung the picture from bright
 *    to dark and back every few seconds.
 *
 *   sanbot-camerad [-v]
 *
 * Runs until SIGTERM or SIGINT. -v logs the exposure once a second.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>

#define SW 1640			/* sensor mode */
#define SH 1232
#define OW (SW / 2)		/* output: a pixel a Bayer block */
#define OH (SH / 2)
#define NBUF 4
#define AE_SETTLE (NBUF + 3)	/* frames until an exposure change is seen */
#define TARGET 118.0		/* mean luma after gamma */
#define LOOP_NAME "Sanbot camera"
#define BLACK 16		/* IMX219 black level, 64 of 1023, in 8 bit samples */

static volatile sig_atomic_t stop;
static int verbose;

static void on_signal(int s)
{
	(void)s;
	stop = 1;
}

/* The /dev node of the V4L2 device (video or v4l-subdev) called @name. */
static int open_by_name(const char *prefix, const char *name, int flags)
{
	DIR *d = opendir("/sys/class/video4linux");
	struct dirent *e;
	int fd = -1;

	if (!d)
		return -1;
	while ((e = readdir(d)) && fd < 0) {
		char path[300], buf[128] = "";
		FILE *f;

		if (strncmp(e->d_name, prefix, strlen(prefix)))
			continue;
		snprintf(path, sizeof(path), "/sys/class/video4linux/%s/name",
			 e->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fgets(buf, sizeof(buf), f))
			buf[strcspn(buf, "\n")] = 0;
		fclose(f);
		if (!strncmp(buf, name, strlen(name))) {
			snprintf(path, sizeof(path), "/dev/%s", e->d_name);
			fd = open(path, flags);
		}
	}
	closedir(d);
	return fd;
}

static int subdev_fmt(int fd, unsigned int pad)
{
	struct v4l2_subdev_format f = {
		.which = V4L2_SUBDEV_FORMAT_ACTIVE,
		.pad = pad,
		.format = {
			.width = SW, .height = SH,
			.code = MEDIA_BUS_FMT_SRGGB8_1X8,
			.field = V4L2_FIELD_NONE,
		},
	};

	return ioctl(fd, VIDIOC_SUBDEV_S_FMT, &f);
}

static int set_ctrl(int fd, unsigned int id, int value)
{
	struct v4l2_control c = { .id = id, .value = value };

	return ioctl(fd, VIDIOC_S_CTRL, &c);
}

static int get_range(int fd, unsigned int id, int *min, int *max)
{
	struct v4l2_queryctrl q = { .id = id };

	if (ioctl(fd, VIDIOC_QUERYCTRL, &q))
		return -1;
	*min = q.minimum;
	*max = q.maximum;
	return 0;
}

/* The sensor's exposure knobs, and where auto exposure has them. */
struct ae {
	int fd;
	int exp_min, exp_max, again_max, dgain_min, dgain_max;
	double total;	/* exposure lines x gain, the one thing it steers */
	int exp, again, dgain;
};

/* IMX219: analogue gain = 256 / (256 - code). */
static double again_of(int code)
{
	return 256.0 / (256 - code);
}

static void ae_apply(struct ae *a)
{
	double t = a->total, g;
	int exp = t < a->exp_max ? (int)t : a->exp_max;

	if (exp < a->exp_min)
		exp = a->exp_min;
	g = t / exp;
	int code = (int)(256 - 256 / (g > 1 ? g : 1));

	if (code > a->again_max)
		code = a->again_max;
	if (code < 0)
		code = 0;
	g /= again_of(code);
	int dg = (int)(256 * (g > 1 ? g : 1));

	if (dg > a->dgain_max)
		dg = a->dgain_max;
	if (dg < a->dgain_min)
		dg = a->dgain_min;
	if (exp != a->exp)
		set_ctrl(a->fd, V4L2_CID_EXPOSURE, exp);
	if (code != a->again)
		set_ctrl(a->fd, V4L2_CID_ANALOGUE_GAIN, code);
	if (dg != a->dgain)
		set_ctrl(a->fd, V4L2_CID_DIGITAL_GAIN, dg);
	a->exp = exp;
	a->again = code;
	a->dgain = dg;
}

int main(int argc, char **argv)
{
	int sensor, csi2, bridge, cap, out;
	uint8_t gamma[1024];
	void *map[NBUF];

	verbose = argc > 1 && !strcmp(argv[1], "-v");
	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);

	sensor = open_by_name("v4l-subdev", "imx219", O_RDWR);
	csi2 = open_by_name("v4l-subdev", "sun8i-a83t-mipi-csi2", O_RDWR);
	bridge = open_by_name("v4l-subdev", "sun6i-csi-bridge", O_RDWR);
	cap = open_by_name("video", "sun6i-csi-capture", O_RDWR);
	out = open_by_name("video", LOOP_NAME, O_RDWR);
	if (sensor < 0 || csi2 < 0 || bridge < 0 || cap < 0) {
		fprintf(stderr, "sanbot-camerad: no IMX219 capture pipeline\n");
		return 1;
	}
	if (out < 0) {
		fprintf(stderr, "sanbot-camerad: no v4l2loopback device \"%s\"\n",
			LOOP_NAME);
		return 1;
	}
	if (subdev_fmt(sensor, 0) || subdev_fmt(csi2, 0) || subdev_fmt(bridge, 0)) {
		perror("sanbot-camerad: media formats");
		return 1;
	}

	/* up to 1/15 s: lengthen the frame with vertical blanking */
	struct ae a = { .fd = sensor };
	int vmin, vmax;

	if (!get_range(sensor, V4L2_CID_VBLANK, &vmin, &vmax)) {
		/* 281.6 MHz, 3448 pixel lines: 5445 lines a 1/15 s frame */
		int vb = 5445 - SH;

		set_ctrl(sensor, V4L2_CID_VBLANK, vb < vmax ? vb : vmax);
	}
	get_range(sensor, V4L2_CID_EXPOSURE, &a.exp_min, &a.exp_max);
	get_range(sensor, V4L2_CID_ANALOGUE_GAIN, &vmin, &a.again_max);
	get_range(sensor, V4L2_CID_DIGITAL_GAIN, &a.dgain_min, &a.dgain_max);
	a.total = 1600;
	a.exp = a.again = a.dgain = -1;
	ae_apply(&a);

	struct v4l2_format cf = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };

	cf.fmt.pix.width = SW;
	cf.fmt.pix.height = SH;
	cf.fmt.pix.pixelformat = V4L2_PIX_FMT_SRGGB8;
	cf.fmt.pix.field = V4L2_FIELD_NONE;
	if (ioctl(cap, VIDIOC_S_FMT, &cf)) {
		perror("sanbot-camerad: capture format");
		return 1;
	}
	unsigned int bpl = cf.fmt.pix.bytesperline;

	struct v4l2_format of = { .type = V4L2_BUF_TYPE_VIDEO_OUTPUT };

	of.fmt.pix.width = OW;
	of.fmt.pix.height = OH;
	of.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
	of.fmt.pix.field = V4L2_FIELD_NONE;
	of.fmt.pix.bytesperline = OW * 2;
	of.fmt.pix.sizeimage = OW * OH * 2;
	of.fmt.pix.colorspace = V4L2_COLORSPACE_SRGB;
	if (ioctl(out, VIDIOC_S_FMT, &of)) {
		perror("sanbot-camerad: loopback format");
		return 1;
	}

	struct v4l2_requestbuffers rb = {
		.count = NBUF, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
		.memory = V4L2_MEMORY_MMAP,
	};
	if (ioctl(cap, VIDIOC_REQBUFS, &rb) || rb.count < 2) {
		perror("sanbot-camerad: buffers");
		return 1;
	}
	for (unsigned int i = 0; i < rb.count; i++) {
		struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
					 .memory = V4L2_MEMORY_MMAP, .index = i };

		if (ioctl(cap, VIDIOC_QUERYBUF, &b))
			return 1;
		map[i] = mmap(NULL, b.length, PROT_READ, MAP_SHARED, cap,
			      b.m.offset);
		if (map[i] == MAP_FAILED || ioctl(cap, VIDIOC_QBUF, &b))
			return 1;
	}
	int t = V4L2_BUF_TYPE_VIDEO_CAPTURE;

	if (ioctl(cap, VIDIOC_STREAMON, &t)) {
		perror("sanbot-camerad: stream on");
		return 1;
	}

	/* sRGB gamma from the 10 bit linear the gains leave */
	for (int i = 0; i < 1024; i++) {
		double v = i / 1023.0;

		v = v <= 0.0031308 ? 12.92 * v : 1.055 * pow(v, 1 / 2.4) - 0.055;
		gamma[i] = (uint8_t)(v * 255 + 0.5);
	}

	uint8_t *raw = malloc((size_t)bpl * SH);
	uint8_t *yuyv = malloc(OW * OH * 2);
	double wr = 1.6, wb = 1.6;	/* white balance, blue and red over green */
	unsigned int frames = 0, settle = AE_SETTLE;

	while (!stop) {
		struct pollfd pf = { .fd = cap, .events = POLLIN };
		struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
					 .memory = V4L2_MEMORY_MMAP };

		if (poll(&pf, 1, 2000) <= 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "sanbot-camerad: no frame in 2 s\n");
			break;
		}
		if (ioctl(cap, VIDIOC_DQBUF, &b))
			continue;
		/* the buffer is uncached: one burst copy, then the work */
		memcpy(raw, map[b.index], (size_t)bpl * SH);
		ioctl(cap, VIDIOC_QBUF, &b);

		/*
		 * gains in 8.8 fixed point: 8 bit samples less the black level
		 * to 10 bit linear, white balanced
		 */
		double full = 4.0 * 255 / (255 - BLACK);
		int gr = (int)(wr * full * 256), gg = (int)(full * 256),
		    gb = (int)(wb * full * 256);
		uint64_t sr = 0, sg = 0, sb = 0, sy = 0;

		for (int y = 0; y < OH; y++) {
			/* the first line carries no picture: repeat the next pair */
			const uint8_t *r0 = raw + (size_t)(2 * (y ? y : 1)) * bpl;
			const uint8_t *r1 = r0 + bpl;
			uint8_t *o = yuyv + (size_t)y * OW * 2;

			for (int x = 0; x < OW; x += 2) {
				int yy[2], uu = 0, vv = 0;

				for (int k = 0; k < 2; k++) {
					int px = 2 * (x + k);
					int R = r0[px] - BLACK,
					    G = ((r0[px + 1] + r1[px]) >> 1) - BLACK,
					    B = r1[px + 1] - BLACK;

					R = R < 0 ? 0 : R;
					G = G < 0 ? 0 : G;
					B = B < 0 ? 0 : B;

					sr += R; sg += G; sb += B;
					R = (R * gr) >> 8; G = (G * gg) >> 8; B = (B * gb) >> 8;
					R = gamma[R > 1023 ? 1023 : R];
					G = gamma[G > 1023 ? 1023 : G];
					B = gamma[B > 1023 ? 1023 : B];
					/* BT.601 full range */
					yy[k] = (77 * R + 150 * G + 29 * B) >> 8;
					uu += ((-43 * R - 85 * G + 128 * B) >> 8) + 128;
					vv += ((128 * R - 107 * G - 21 * B) >> 8) + 128;
					sy += yy[k];
				}
				o[2 * x] = yy[0];
				o[2 * x + 1] = uu >> 1;
				o[2 * x + 2] = yy[1];
				o[2 * x + 3] = vv >> 1;
			}
		}
		if (write(out, yuyv, OW * OH * 2) < 0 && errno != EAGAIN) {
			perror("sanbot-camerad: loopback write");
			break;
		}

		/* grey world, slowly; exposure towards the target mean */
		if (sg) {
			double tr = (double)sg / (sr + 1), tb = (double)sg / (sb + 1);

			tr = tr < 0.5 ? 0.5 : tr > 4 ? 4 : tr;
			tb = tb < 0.5 ? 0.5 : tb > 4 ? 4 : tb;
			wr += (tr - wr) * 0.1;
			wb += (tb - wb) * 0.1;
		}
		double mean = (double)sy / (OW * OH), ratio;

		/*
		 * gamma space to linear, roughly, for the step, and most of
		 * the way rather than all of it
		 */
		ratio = pow(TARGET / (mean > 1 ? mean : 1), 2.2 * 0.7);
		ratio = ratio < 0.5 ? 0.5 : ratio > 2 ? 2 : ratio;
		if (settle)
			settle--;
		else if (mean < TARGET * 0.85 || mean > TARGET * 1.15) {
			double lo = a.exp_min, hi = (double)a.exp_max *
				again_of(a.again_max) * a.dgain_max / 256.0;

			a.total *= ratio;
			a.total = a.total < lo ? lo : a.total > hi ? hi : a.total;
			ae_apply(&a);
			settle = AE_SETTLE;
		}
		if (verbose && ++frames % 15 == 0)
			fprintf(stderr, "mean %.0f exposure %d again %d dgain %d wb r %.2f b %.2f\n",
				mean, a.exp, a.again, a.dgain, wr, wb);
	}
	ioctl(cap, VIDIOC_STREAMOFF, &t);
	return 0;
}
