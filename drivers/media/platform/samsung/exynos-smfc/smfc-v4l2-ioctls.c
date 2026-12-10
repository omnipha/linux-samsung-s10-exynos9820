// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2015 Samsung Electronics Co., Ltd.
 *		http://www.samsung.com
 *
 * V4L2 ioctl and control handlers for Samsung Exynos SMFC Driver.
 * Ported from LineageOS/android_kernel_samsung_exynos9820 (lineage-20).
 */

#include <linux/kernel.h>
#include <linux/sizes.h>

#include "smfc.h"

/* Driver-specific JPEG controls */
#define V4L2_CID_JPEG_SEC_COMP_QUALITY	(V4L2_CID_JPEG_CLASS_BASE + 20)
#define V4L2_CID_JPEG_QTABLES2		(V4L2_CID_JPEG_CLASS_BASE + 22)

#define SMFC_FMT_MAIN_SIZE(val) ((val) & 0xFFFF)
#define SMFC_FMT_SEC_SIZE(val) (((val) >> 16) & 0xFFFF)

const struct smfc_image_format smfc_image_formats[] = {
	{
		/* JPEG should be the first format */
		.description	= "Baseline JPEG(Sequential DCT)",
		.v4l2_pixfmt	= V4L2_PIX_FMT_JPEG,
		.regcfg		= 0,
		.bpp_buf	= {0},
		.bpp_pix	= {0},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		/* YUYV is the default uncompressed format */
		.description	= "YUV4:2:2 1-Plane 16BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YUYV,
		.regcfg		= SMFC_IMGFMT_YUYV,
		.bpp_buf	= {16},
		.bpp_pix	= {16},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 1,
	}, {
		.description	= "YUV4:2:2 1-Plane 16BPP (YVYU)",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YVYU,
		.regcfg		= SMFC_IMGFMT_YVYU,
		.bpp_buf	= {16},
		.bpp_pix	= {16},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 1,
	}, {
		.description	= "YUV4:2:2 2-Plane 16BPP (NV16)",
		.v4l2_pixfmt	= V4L2_PIX_FMT_NV16,
		.regcfg		= SMFC_IMGFMT_NV16,
		.bpp_buf	= {16},
		.bpp_pix	= {8, 8, 0},
		.num_planes	= 2,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 1,
	}, {
		.description	= "YUV4:2:2 2-Plane 16BPP (NV61)",
		.v4l2_pixfmt	= V4L2_PIX_FMT_NV61,
		.regcfg		= SMFC_IMGFMT_NV61,
		.bpp_buf	= {16},
		.bpp_pix	= {8, 8, 0},
		.num_planes	= 2,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 1,
	}, {
		.description	= "YUV4:2:2 3-Plane 16BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YUV422P,
		.regcfg		= SMFC_IMGFMT_YUV422,
		.bpp_buf	= {16},
		.bpp_pix	= {8, 2, 2},
		.num_planes	= 3,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 1,
	}, {
		.description	= "YUV4:2:0 2-Plane(Cb/Cr) 12BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_NV12,
		.regcfg		= SMFC_IMGFMT_NV12,
		.bpp_buf	= {12},
		.bpp_pix	= {8, 4, 0},
		.num_planes	= 2,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YUV4:2:0 2-Plane(Cr/Cb) 12BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_NV21,
		.regcfg		= SMFC_IMGFMT_NV21,
		.bpp_buf	= {12},
		.bpp_pix	= {8, 4, 0},
		.num_planes	= 2,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YUV4:2:0 3-Plane 12BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YUV420,
		.regcfg		= SMFC_IMGFMT_YUV420P,
		.bpp_buf	= {12},
		.bpp_pix	= {8, 2, 2},
		.num_planes	= 3,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YVU4:2:0 3-Plane 12BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YVU420,
		.regcfg		= SMFC_IMGFMT_YVU420P,
		.bpp_buf	= {12},
		.bpp_pix	= {8, 2, 2},
		.num_planes	= 3,
		.num_buffers	= 1,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YUV4:4:4 3-Plane 24BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YUV444,
		.regcfg		= SMFC_IMGFMT_YUV444,
		.bpp_buf	= {24},
		.bpp_pix	= {8, 8, 8},
		.num_planes	= 3,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		.description	= "RGB565 LE 16BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_RGB565,
		.regcfg		= SMFC_IMGFMT_RGB565,
		.bpp_buf	= {16},
		.bpp_pix	= {16},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		.description	= "RGB565 BE 16BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_RGB565X,
		.regcfg		= SMFC_IMGFMT_BGR565,
		.bpp_buf	= {16},
		.bpp_pix	= {16},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		.description	= "RGB888 LE 24BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_RGB24,
		.regcfg		= SMFC_IMGFMT_RGB24,
		.bpp_buf	= {24},
		.bpp_pix	= {24},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		.description	= "RGB888 BE 24BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_BGR24,
		.regcfg		= SMFC_IMGFMT_BGR24,
		.bpp_buf	= {24},
		.bpp_pix	= {24},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		.description	= "ABGR8888 LE 32BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_RGB32,
		.regcfg		= SMFC_IMGFMT_RGBA32,
		.bpp_buf	= {32},
		.bpp_pix	= {32},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	}, {
		.description	= "ARGB8888 BE 32BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_BGR32,
		.regcfg		= SMFC_IMGFMT_BGRA32,
		.bpp_buf	= {32},
		.bpp_pix	= {32},
		.num_planes	= 1,
		.num_buffers	= 1,
		.chroma_hfactor	= 1,
		.chroma_vfactor	= 1,
	},
	/* Multi-buffer formats must stay at the end for VIDIOC_ENUM_FMT */
	{
		.description	= "YUV4:2:0 2-MPlane(Cb/Cr) 8+4BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_NV12M,
		.regcfg		= SMFC_IMGFMT_NV12,
		.bpp_buf	= {8, 4},
		.bpp_pix	= {8, 4},
		.num_planes	= 2,
		.num_buffers	= 2,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YUV4:2:0 2-MPlane(Cr/Cb) 8+4BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_NV21M,
		.regcfg		= SMFC_IMGFMT_NV21,
		.bpp_buf	= {8, 4},
		.bpp_pix	= {8, 4},
		.num_planes	= 2,
		.num_buffers	= 2,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YUV4:2:0 3-MPlane 8+2+2BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YUV420M,
		.regcfg		= SMFC_IMGFMT_YUV420P,
		.bpp_buf	= {8, 2, 2},
		.bpp_pix	= {8, 2, 2},
		.num_planes	= 3,
		.num_buffers	= 3,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}, {
		.description	= "YVU4:2:0 3-MPlane 8+2+2BPP",
		.v4l2_pixfmt	= V4L2_PIX_FMT_YVU420M,
		.regcfg		= SMFC_IMGFMT_YVU420P,
		.bpp_buf	= {8, 2, 2},
		.bpp_pix	= {8, 2, 2},
		.num_planes	= 3,
		.num_buffers	= 3,
		.chroma_hfactor	= 2,
		.chroma_vfactor	= 2,
	}
};

static const struct smfc_image_format *smfc_find_format(
				struct smfc_dev *smfc, __u32 v4l2_pixfmt)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(smfc_image_formats); i++)
		if (smfc_image_formats[i].v4l2_pixfmt == v4l2_pixfmt)
			return &smfc_image_formats[i];

	dev_warn(smfc->dev, "Pixel format %#08x is not supported\n",
		 v4l2_pixfmt);

	return SMFC_DEFAULT_OUTPUT_FORMAT;
}

static const char *buf_type_name(__u32 type)
{
	return V4L2_TYPE_IS_OUTPUT(type) ? "output" : "capture";
}

static u32 smfc_calc_jpeg_sizeimage(const struct smfc_ctx *ctx,
				    __u32 width, __u32 height)
{
	u32 w = SMFC_FMT_MAIN_SIZE(width) ? SMFC_FMT_MAIN_SIZE(width) : ctx->width;
	u32 h = SMFC_FMT_MAIN_SIZE(height) ? SMFC_FMT_MAIN_SIZE(height) : ctx->height;
	u64 bytes;

	if (!w || !h)
		return SZ_64K;

	bytes = (u64)w * h * 2 + SZ_4K;
	return (u32)clamp_t(u64, ALIGN(bytes, PAGE_SIZE), PAGE_SIZE, SZ_64M);
}

static int smfc_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct smfc_ctx *ctx = container_of(ctrl->handler,
					    struct smfc_ctx, v4l2_ctrlhdlr);

	switch (ctrl->id) {
	case V4L2_CID_JPEG_COMPRESSION_QUALITY:
		ctx->quality_factor = (unsigned char)ctrl->val;
		break;
	case V4L2_CID_JPEG_SEC_COMP_QUALITY:
		ctx->thumb_quality_factor = (unsigned char)ctrl->val;
		break;
	case V4L2_CID_JPEG_RESTART_INTERVAL:
		ctx->restart_interval = (unsigned char)ctrl->val;
		break;
	case V4L2_CID_JPEG_CHROMA_SUBSAMPLING:
		switch (ctrl->val) {
		case V4L2_JPEG_CHROMA_SUBSAMPLING_444:
			ctx->chroma_hfactor = 1;
			ctx->chroma_vfactor = 1;
			break;
		case V4L2_JPEG_CHROMA_SUBSAMPLING_420:
			ctx->chroma_hfactor = 2;
			ctx->chroma_vfactor = 2;
			break;
		case V4L2_JPEG_CHROMA_SUBSAMPLING_411:
			ctx->chroma_hfactor = 4;
			ctx->chroma_vfactor = 1;
			break;
		case V4L2_JPEG_CHROMA_SUBSAMPLING_GRAY:
			ctx->chroma_hfactor = 0;
			ctx->chroma_vfactor = 0;
			break;
		case V4L2_JPEG_CHROMA_SUBSAMPLING_410:
			dev_info(ctx->smfc->dev,
				 "Compression to YUV410 is not supported, using 4:2:2\n");
			fallthrough;
		case V4L2_JPEG_CHROMA_SUBSAMPLING_422:
		default:
			ctx->chroma_hfactor = 2;
			ctx->chroma_vfactor = 1;
			break;
		}
		break;
	case V4L2_CID_JPEG_QTABLES2:
		ctx->quality_factor = 0;
		break;
	default:
		dev_err(ctx->smfc->dev, "Unsupported CID %#x\n", ctrl->id);
		return -EINVAL;
	}

	return 0;
}

static const struct v4l2_ctrl_ops smfc_ctrl_ops = {
	.s_ctrl = smfc_s_ctrl,
};

/**
 * smfc_init_controls() - Register V4L2 JPEG controls for a codec context.
 * @smfc: SMFC device instance.
 * @hdlr: Per-context V4L2 control handler.
 */
int smfc_init_controls(struct smfc_dev *smfc, struct v4l2_ctrl_handler *hdlr)
{
	struct smfc_ctx *ctx =
		container_of(hdlr, struct smfc_ctx, v4l2_ctrlhdlr);
	struct v4l2_ctrl_config ctrlcfg;
	const char *msg;

	v4l2_ctrl_handler_init(hdlr, 5);

	if (!v4l2_ctrl_new_std(hdlr, &smfc_ctrl_ops,
			       V4L2_CID_JPEG_COMPRESSION_QUALITY,
			       1, 100, 1, 96)) {
		msg = "quality factor";
		goto err;
	}

	if (!v4l2_ctrl_new_std(hdlr, &smfc_ctrl_ops,
			       V4L2_CID_JPEG_RESTART_INTERVAL,
			       0, 64, 1, 0)) {
		msg = "restart interval";
		goto err;
	}

	if (!v4l2_ctrl_new_std_menu(hdlr, &smfc_ctrl_ops,
				    V4L2_CID_JPEG_CHROMA_SUBSAMPLING,
				    V4L2_JPEG_CHROMA_SUBSAMPLING_GRAY, 0,
				    V4L2_JPEG_CHROMA_SUBSAMPLING_422)) {
		msg = "chroma subsampling";
		goto err;
	}

	memset(&ctrlcfg, 0, sizeof(ctrlcfg));
	ctrlcfg.ops = &smfc_ctrl_ops;
	ctrlcfg.id = V4L2_CID_JPEG_SEC_COMP_QUALITY;
	ctrlcfg.name = "Quality factor of secondary image";
	ctrlcfg.type = V4L2_CTRL_TYPE_INTEGER;
	ctrlcfg.min = 1;
	ctrlcfg.max = 100;
	ctrlcfg.step = 1;
	ctrlcfg.def = 50;
	if (!v4l2_ctrl_new_custom(hdlr, &ctrlcfg, NULL)) {
		msg = "secondary quality factor";
		goto err;
	}

	memset(&ctrlcfg, 0, sizeof(ctrlcfg));
	ctrlcfg.ops = &smfc_ctrl_ops;
	ctrlcfg.id = V4L2_CID_JPEG_QTABLES2;
	ctrlcfg.name = "Quantization table configuration";
	ctrlcfg.type = V4L2_CTRL_TYPE_U8;
	ctrlcfg.min = 1;
	ctrlcfg.max = 255;
	ctrlcfg.step = 1;
	ctrlcfg.def = 1;
	ctrlcfg.dims[0] = SMFC_MCU_SIZE;
	ctrlcfg.dims[1] = 2;
	ctx->ctrl_qtbl2 = v4l2_ctrl_new_custom(hdlr, &ctrlcfg, NULL);
	if (!ctx->ctrl_qtbl2) {
		msg = "Q-Table";
		goto err;
	}

	return 0;
err:
	v4l2_ctrl_handler_free(hdlr);
	dev_err(smfc->dev, "Failed to install %s control (%d)\n",
		msg, hdlr->error);
	return hdlr->error;
}

static int smfc_v4l2_querycap(struct file *filp, void *fh,
			      struct v4l2_capability *cap)
{
	struct smfc_dev *smfc = video_drvdata(filp);

	strscpy(cap->driver, MODULE_NAME, sizeof(cap->driver));
	strscpy(cap->card, "Samsung Exynos SMFC JPEG", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "platform:%s",
		 dev_name(smfc->dev));

	return 0;
}

static int smfc_v4l2_enum_fmt(struct file *filp, void *fh,
			      struct v4l2_fmtdesc *f)
{
	const struct smfc_image_format *fmt;

	if (f->index >= ARRAY_SIZE(smfc_image_formats))
		return -EINVAL;

	fmt = &smfc_image_formats[f->index];
	if (!V4L2_TYPE_IS_MULTIPLANAR(f->type) && fmt->num_buffers > 1)
		return -EINVAL;

	strscpy(f->description, fmt->description, sizeof(f->description));
	f->pixelformat = fmt->v4l2_pixfmt;
	if (is_jpeg(fmt))
		f->flags = V4L2_FMT_FLAG_COMPRESSED;

	return 0;
}

static int smfc_v4l2_g_fmt_mplane(struct file *filp, void *fh,
				  struct v4l2_format *f)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);
	unsigned int i;

	f->fmt.pix_mp.width = ctx->width;
	f->fmt.pix_mp.height = ctx->height;

	if (smfc_is_compressed_type(ctx, f->type)) {
		f->fmt.pix_mp.pixelformat = V4L2_PIX_FMT_JPEG;
		f->fmt.pix_mp.num_planes = 1;
		f->fmt.pix_mp.plane_fmt[0].bytesperline = 0;
		f->fmt.pix_mp.plane_fmt[0].sizeimage =
			smfc_calc_jpeg_sizeimage(ctx, ctx->width, ctx->height);
	} else {
		f->fmt.pix_mp.pixelformat = ctx->img_fmt->v4l2_pixfmt;
		f->fmt.pix_mp.num_planes = ctx->img_fmt->num_buffers;
		for (i = 0; i < ctx->img_fmt->num_buffers; i++) {
			f->fmt.pix_mp.plane_fmt[i].bytesperline =
				(ctx->width * ctx->img_fmt->bpp_buf[i]) / 8;
			f->fmt.pix_mp.plane_fmt[i].sizeimage =
				f->fmt.pix_mp.plane_fmt[i].bytesperline *
				ctx->height;
		}
	}

	f->fmt.pix_mp.field = V4L2_FIELD_NONE;
	return 0;
}

static int smfc_v4l2_g_fmt(struct file *filp, void *fh, struct v4l2_format *f)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);

	if (ctx->img_fmt->num_buffers > 1) {
		dev_err(ctx->smfc->dev,
			"Single-plane G_FMT cannot represent multi-buffer format %s\n",
			ctx->img_fmt->description);
		return -EINVAL;
	}

	f->fmt.pix.width = ctx->width;
	f->fmt.pix.height = ctx->height;

	if (smfc_is_compressed_type(ctx, f->type)) {
		f->fmt.pix.pixelformat = V4L2_PIX_FMT_JPEG;
		f->fmt.pix.bytesperline = 0;
		f->fmt.pix.sizeimage =
			smfc_calc_jpeg_sizeimage(ctx, ctx->width, ctx->height);
	} else {
		f->fmt.pix.pixelformat = ctx->img_fmt->v4l2_pixfmt;
		f->fmt.pix.bytesperline =
			(ctx->width * ctx->img_fmt->bpp_buf[0]) / 8;
		f->fmt.pix.sizeimage = f->fmt.pix.bytesperline * ctx->height;
	}

	f->fmt.pix.field = V4L2_FIELD_NONE;
	return 0;
}

static bool __smfc_check_image_size(struct device *dev, __u32 type,
				    const struct smfc_image_format *smfc_fmt,
				    __u32 width, __u32 height)
{
	__u32 min_width = SMFC_MIN_WIDTH << smfc_fmt->chroma_hfactor;
	__u32 min_height = SMFC_MIN_HEIGHT << smfc_fmt->chroma_vfactor;

	if (width < min_width || height < min_height) {
		dev_warn(dev, "Too small image size(%ux%u) for '%s'\n",
			 width, height, buf_type_name(type));
		return false;
	}

	if (width > SMFC_MAX_WIDTH || height > SMFC_MAX_HEIGHT) {
		dev_warn(dev, "Too large image size(%ux%u) for '%s'\n",
			 width, height, buf_type_name(type));
		return false;
	}

	if ((width % smfc_fmt->chroma_hfactor) != 0 ||
	    (height % smfc_fmt->chroma_vfactor) != 0) {
		dev_err(dev, "Invalid size %ux%u for format '%s'\n",
			width, height, smfc_fmt->description);
		return false;
	}

	return true;
}

static bool smfc_check_image_size(struct device *dev, __u32 type,
				  const struct smfc_image_format *smfc_fmt,
				  __u32 width, __u32 height)
{
	__u32 twidth = SMFC_FMT_SEC_SIZE(width);
	__u32 theight = SMFC_FMT_SEC_SIZE(height);

	width = SMFC_FMT_MAIN_SIZE(width);
	height = SMFC_FMT_MAIN_SIZE(height);

	if (!__smfc_check_image_size(dev, type, smfc_fmt, width, height))
		return false;

	if (!twidth || !theight)
		return true;

	return __smfc_check_image_size(dev, type, smfc_fmt, twidth, theight);
}

static bool smfc_check_capable_of_decompression(const struct smfc_dev *smfc,
						const struct smfc_image_format *smfc_fmt,
						__u32 type)
{
	if (smfc_is_capable(smfc, V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION))
		return true;

	if (is_jpeg(smfc_fmt) != V4L2_TYPE_IS_OUTPUT(type))
		return true;

	dev_err(smfc->dev, "Decompression is not supported (ver.%08X)\n",
		smfc->hwver);
	return false;
}

static void smfc_calc_crop(struct smfc_ctx *ctx, const struct v4l2_rect *r)
{
	u32 left = r->left;
	u32 top = r->top;
	u32 frame_width = ctx->width;
	u32 crop_width = r->width;
	unsigned char bpp_pix = ctx->img_fmt->bpp_pix[0] / 8;
	unsigned char chroma_hfactor = ctx->img_fmt->chroma_hfactor;
	unsigned char chroma_vfactor = ctx->img_fmt->chroma_vfactor;
	unsigned int i;

	ctx->crop.po[0] = (frame_width * top + left) * bpp_pix;
	ctx->crop.so[0] = (frame_width - crop_width) * bpp_pix;

	for (i = 1; i < ctx->img_fmt->num_planes; i++) {
		ctx->crop.po[i] = (frame_width * top / chroma_vfactor + left) *
				  bpp_pix * 2 / chroma_hfactor / i;
		ctx->crop.so[i] = (frame_width - crop_width) * bpp_pix *
				  2 / chroma_hfactor / i;

		if (i == 2) {
			ctx->crop.po[i - 1] = ctx->crop.po[i];
			ctx->crop.so[i - 1] = ctx->crop.so[i];
		}
	}
}

static bool smfc_v4l2_init_fmt_mplane(const struct smfc_ctx *ctx,
				      const struct smfc_image_format *smfc_fmt,
				      __u32 type,
				      struct v4l2_pix_format_mplane *pix_mp)
{
	__u32 main_w = SMFC_FMT_MAIN_SIZE(pix_mp->width);
	__u32 main_h = SMFC_FMT_MAIN_SIZE(pix_mp->height);
	unsigned int i;

	if (!smfc_check_capable_of_decompression(ctx->smfc, smfc_fmt, type))
		return false;

	if (!smfc_check_image_size(ctx->smfc->dev, type, smfc_fmt,
				   pix_mp->width, pix_mp->height))
		return false;

	pix_mp->pixelformat = smfc_fmt->v4l2_pixfmt;
	pix_mp->field = V4L2_FIELD_NONE;
	pix_mp->num_planes = smfc_fmt->num_buffers;

	if (is_jpeg(smfc_fmt)) {
		pix_mp->plane_fmt[0].bytesperline = 0;
		pix_mp->plane_fmt[0].sizeimage =
			smfc_calc_jpeg_sizeimage(ctx, pix_mp->width, pix_mp->height);
	} else {
		for (i = 0; i < smfc_fmt->num_buffers; i++) {
			pix_mp->plane_fmt[i].bytesperline =
				(main_w * smfc_fmt->bpp_buf[i]) / 8;
			pix_mp->plane_fmt[i].sizeimage =
				pix_mp->plane_fmt[i].bytesperline * main_h;
		}
	}

	if (SMFC_FMT_SEC_SIZE(pix_mp->width) &&
	    SMFC_FMT_SEC_SIZE(pix_mp->height)) {
		__u32 sec_w = SMFC_FMT_SEC_SIZE(pix_mp->width);
		__u32 sec_h = SMFC_FMT_SEC_SIZE(pix_mp->height);

		if (is_jpeg(smfc_fmt)) {
			pix_mp->plane_fmt[1].bytesperline = 0;
			pix_mp->plane_fmt[1].sizeimage =
				smfc_calc_jpeg_sizeimage(ctx, sec_w, sec_h);
		} else {
			for (i = 0; i < smfc_fmt->num_buffers; i++) {
				unsigned int idx = smfc_fmt->num_buffers + i;

				pix_mp->plane_fmt[idx].bytesperline =
					(sec_w * smfc_fmt->bpp_buf[i]) / 8;
				pix_mp->plane_fmt[idx].sizeimage =
					pix_mp->plane_fmt[idx].bytesperline *
					sec_h;
			}
		}
	}

	return true;
}

static int smfc_v4l2_try_fmt_mplane(struct file *filp, void *fh,
				    struct v4l2_format *f)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);
	const struct smfc_image_format *smfc_fmt =
		smfc_find_format(ctx->smfc, f->fmt.pix_mp.pixelformat);

	return smfc_v4l2_init_fmt_mplane(ctx, smfc_fmt, f->type,
					 &f->fmt.pix_mp) ? 0 : -EINVAL;
}

static int smfc_set_vq_type(struct vb2_queue *vq, __u32 type)
{
	int ret = vb2_queue_change_type(vq, type);

	if (!ret)
		vq->is_multiplanar = V4L2_TYPE_IS_MULTIPLANAR(type);

	return ret;
}

static int smfc_v4l2_prepare_s_fmt(struct smfc_ctx *ctx,
				   const struct smfc_image_format *smfc_fmt,
				   __u32 type)
{
	struct vb2_queue *thisvq = v4l2_m2m_get_vq(ctx->fh.m2m_ctx, type);
	struct vb2_queue *othervq = v4l2_m2m_get_vq(ctx->fh.m2m_ctx,
			V4L2_TYPE_IS_OUTPUT(type) ?
				V4L2_BUF_TYPE_VIDEO_CAPTURE :
				V4L2_BUF_TYPE_VIDEO_OUTPUT);
	u32 flags;

	if (vb2_get_num_buffers(thisvq) > 0) {
		dev_err(ctx->smfc->dev,
			"S_FMT after REQBUFS is not allowed\n");
		return -EBUSY;
	}

	flags = smfc_config_ctxflag(ctx, SMFC_CTX_COMPRESS,
				    is_jpeg(smfc_fmt) != V4L2_TYPE_IS_OUTPUT(type));

	if (vb2_get_num_buffers(othervq) > 0 &&
	    (flags & SMFC_CTX_COMPRESS) != (ctx->flags & SMFC_CTX_COMPRESS)) {
		dev_err(ctx->smfc->dev,
			"Changing mode is prohibited after REQBUFS\n");
		ctx->flags = flags;
		return -EBUSY;
	}

	if (smfc_set_vq_type(thisvq, type)) {
		ctx->flags = flags;
		return -EBUSY;
	}

	return 0;
}

static __u32 v4l2_to_multiplane_type(__u32 type)
{
	/* V4L2_BUF_TYPE_VIDEO_CAPTURE + 8 == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE */
	return V4L2_TYPE_IS_MULTIPLANAR(type) ? type : type + 8;
}

static void smfc_apply_image_dims(struct smfc_ctx *ctx,
				  const struct smfc_image_format *smfc_fmt,
				  __u32 width, __u32 height, bool allow_b2b)
{
	if (is_jpeg(smfc_fmt)) {
		if (!ctx->width || !ctx->height) {
			ctx->width = SMFC_FMT_MAIN_SIZE(width);
			ctx->height = SMFC_FMT_MAIN_SIZE(height);
		}
		return;
	}

	ctx->img_fmt = smfc_fmt;
	ctx->width = SMFC_FMT_MAIN_SIZE(width);
	ctx->height = SMFC_FMT_MAIN_SIZE(height);
	if (allow_b2b) {
		ctx->thumb_width = SMFC_FMT_SEC_SIZE(width);
		ctx->thumb_height = SMFC_FMT_SEC_SIZE(height);
	} else {
		ctx->thumb_width = 0;
		ctx->thumb_height = 0;
	}

	memset(&ctx->crop, 0, sizeof(ctx->crop));
	ctx->crop.width = ctx->width;
	ctx->crop.height = ctx->height;
}

static int smfc_v4l2_s_fmt_mplane(struct file *filp, void *fh,
				  struct v4l2_format *f)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);
	const struct smfc_image_format *smfc_fmt =
		smfc_find_format(ctx->smfc, f->fmt.pix_mp.pixelformat);
	int ret;

	ret = smfc_v4l2_prepare_s_fmt(ctx, smfc_fmt, f->type);
	if (ret)
		return ret;

	if (!smfc_v4l2_init_fmt_mplane(ctx, smfc_fmt, f->type, &f->fmt.pix_mp))
		return -EINVAL;

	if (!is_jpeg(smfc_fmt) &&
	    SMFC_FMT_SEC_SIZE(f->fmt.pix_mp.width) &&
	    SMFC_FMT_SEC_SIZE(f->fmt.pix_mp.height)) {
		if (!smfc_is_capable(ctx->smfc,
				     V4L2_CAP_EXYNOS_JPEG_B2B_COMPRESSION)) {
			dev_err(ctx->smfc->dev,
				"Back-to-back mode not supported (ver.%08X)\n",
				ctx->smfc->hwver);
			return -EINVAL;
		}
		ctx->flags |= SMFC_CTX_B2B_COMPRESS;
	} else if (!is_jpeg(smfc_fmt)) {
		ctx->flags &= ~SMFC_CTX_B2B_COMPRESS;
	}

	smfc_apply_image_dims(ctx, smfc_fmt,
			      f->fmt.pix_mp.width, f->fmt.pix_mp.height, true);

	if (ctx->flags & SMFC_CTX_B2B_COMPRESS) {
		struct vb2_queue *othervq = v4l2_m2m_get_vq(ctx->fh.m2m_ctx,
				V4L2_TYPE_IS_OUTPUT(f->type) ?
					V4L2_BUF_TYPE_VIDEO_CAPTURE :
					V4L2_BUF_TYPE_VIDEO_OUTPUT);
		ret = smfc_set_vq_type(othervq,
				       v4l2_to_multiplane_type(othervq->type));
		if (ret)
			return ret;
	}

	return 0;
}

static bool smfc_v4l2_init_fmt(const struct smfc_ctx *ctx,
			       const struct smfc_image_format *smfc_fmt,
			       __u32 type, struct v4l2_pix_format *pix)
{
	if (smfc_fmt->num_buffers > 1) {
		dev_err(ctx->smfc->dev,
			"Multi-buffer format %s requires MPLANE API\n",
			smfc_fmt->description);
		return false;
	}

	if (!smfc_check_capable_of_decompression(ctx->smfc, smfc_fmt, type))
		return false;

	if (!smfc_check_image_size(ctx->smfc->dev, type, smfc_fmt,
				   pix->width, pix->height))
		return false;

	pix->pixelformat = smfc_fmt->v4l2_pixfmt;
	pix->field = V4L2_FIELD_NONE;

	if (is_jpeg(smfc_fmt)) {
		pix->bytesperline = 0;
		pix->sizeimage =
			smfc_calc_jpeg_sizeimage(ctx, pix->width, pix->height);
	} else {
		pix->bytesperline = (pix->width * smfc_fmt->bpp_buf[0]) / 8;
		pix->sizeimage = pix->bytesperline * pix->height;
	}

	return true;
}

static int smfc_v4l2_try_fmt(struct file *filp, void *fh, struct v4l2_format *f)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);
	const struct smfc_image_format *smfc_fmt =
		smfc_find_format(ctx->smfc, f->fmt.pix.pixelformat);

	return smfc_v4l2_init_fmt(ctx, smfc_fmt, f->type, &f->fmt.pix) ?
		0 : -EINVAL;
}

static int smfc_v4l2_s_fmt(struct file *filp, void *fh, struct v4l2_format *f)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);
	const struct smfc_image_format *smfc_fmt =
		smfc_find_format(ctx->smfc, f->fmt.pix.pixelformat);
	int ret;

	ret = smfc_v4l2_prepare_s_fmt(ctx, smfc_fmt, f->type);
	if (ret)
		return ret;

	if (!smfc_v4l2_init_fmt(ctx, smfc_fmt, f->type, &f->fmt.pix))
		return -EINVAL;

	if (!is_jpeg(smfc_fmt))
		ctx->flags &= ~SMFC_CTX_B2B_COMPRESS;

	smfc_apply_image_dims(ctx, smfc_fmt,
			      f->fmt.pix.width, f->fmt.pix.height, false);
	return 0;
}

static int smfc_v4l2_g_selection(struct file *file, void *fh,
				 struct v4l2_selection *s)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(file);

	if (!V4L2_TYPE_IS_OUTPUT(s->type))
		return -EINVAL;

	switch (s->target) {
	case V4L2_SEL_TGT_CROP:
		s->r.left = 0;
		s->r.top = 0;
		s->r.width = ctx->crop.width ? ctx->crop.width : ctx->width;
		s->r.height = ctx->crop.height ? ctx->crop.height : ctx->height;
		return 0;
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP_BOUNDS:
		s->r.left = 0;
		s->r.top = 0;
		s->r.width = ctx->width ? ctx->width : SMFC_MAX_WIDTH;
		s->r.height = ctx->height ? ctx->height : SMFC_MAX_HEIGHT;
		return 0;
	default:
		return -EINVAL;
	}
}

static int smfc_v4l2_s_selection(struct file *file, void *fh,
				 struct v4l2_selection *s)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(file);
	unsigned int i;

	if (!V4L2_TYPE_IS_OUTPUT(s->type) || s->target != V4L2_SEL_TGT_CROP)
		return -EINVAL;

	if (s->r.left < 0 || s->r.top < 0 ||
	    s->r.width < 16 || s->r.height < 16) {
		v4l2_err(&ctx->smfc->v4l2_dev,
			 "Invalid crop region (%d,%d):%ux%u\n",
			 s->r.left, s->r.top, s->r.width, s->r.height);
		return -EINVAL;
	}

	if ((u32)(s->r.left + s->r.width) > ctx->width ||
	    (u32)(s->r.top + s->r.height) > ctx->height) {
		v4l2_err(&ctx->smfc->v4l2_dev,
			 "Crop (%d,%d):%ux%u overflows the image %ux%u\n",
			 s->r.left, s->r.top, s->r.width, s->r.height,
			 ctx->width, ctx->height);
		return -EINVAL;
	}

	ctx->crop.width = s->r.width;
	ctx->crop.height = s->r.height;
	for (i = 0; i < SMFC_MAX_NUM_COMP; i++) {
		ctx->crop.po[i] = 0;
		ctx->crop.so[i] = 0;
	}

	smfc_calc_crop(ctx, &s->r);
	return 0;
}

const struct v4l2_ioctl_ops smfc_v4l2_ioctl_ops = {
	.vidioc_querycap		= smfc_v4l2_querycap,
	.vidioc_enum_fmt_vid_cap	= smfc_v4l2_enum_fmt,
	.vidioc_enum_fmt_vid_out	= smfc_v4l2_enum_fmt,
	.vidioc_g_fmt_vid_cap		= smfc_v4l2_g_fmt,
	.vidioc_g_fmt_vid_out		= smfc_v4l2_g_fmt,
	.vidioc_g_fmt_vid_cap_mplane	= smfc_v4l2_g_fmt_mplane,
	.vidioc_g_fmt_vid_out_mplane	= smfc_v4l2_g_fmt_mplane,
	.vidioc_try_fmt_vid_cap		= smfc_v4l2_try_fmt,
	.vidioc_try_fmt_vid_out		= smfc_v4l2_try_fmt,
	.vidioc_try_fmt_vid_cap_mplane	= smfc_v4l2_try_fmt_mplane,
	.vidioc_try_fmt_vid_out_mplane	= smfc_v4l2_try_fmt_mplane,
	.vidioc_s_fmt_vid_cap		= smfc_v4l2_s_fmt,
	.vidioc_s_fmt_vid_out		= smfc_v4l2_s_fmt,
	.vidioc_s_fmt_vid_cap_mplane	= smfc_v4l2_s_fmt_mplane,
	.vidioc_s_fmt_vid_out_mplane	= smfc_v4l2_s_fmt_mplane,
	.vidioc_g_selection		= smfc_v4l2_g_selection,
	.vidioc_s_selection		= smfc_v4l2_s_selection,

	.vidioc_reqbufs			= v4l2_m2m_ioctl_reqbufs,
	.vidioc_querybuf		= v4l2_m2m_ioctl_querybuf,
	.vidioc_qbuf			= v4l2_m2m_ioctl_qbuf,
	.vidioc_dqbuf			= v4l2_m2m_ioctl_dqbuf,
	.vidioc_prepare_buf		= v4l2_m2m_ioctl_prepare_buf,
	.vidioc_expbuf			= v4l2_m2m_ioctl_expbuf,

	.vidioc_streamon		= v4l2_m2m_ioctl_streamon,
	.vidioc_streamoff		= v4l2_m2m_ioctl_streamoff,

	.vidioc_log_status		= v4l2_ctrl_log_status,
};
