/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2015 Samsung Electronics Co., Ltd.
 *		http://www.samsung.com
 *
 * The main header file of Samsung Exynos SMFC Driver.
 * Ported from LineageOS/android_kernel_samsung_exynos9820 (lineage-20).
 */

#ifndef _MEDIA_EXYNOS_SMFC_H_
#define _MEDIA_EXYNOS_SMFC_H_

#include <linux/io.h>
#include <linux/ktime.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-device.h>
#include <media/v4l2-mem2mem.h>
#include <media/v4l2-ctrls.h>

#include "smfc-regs.h"

#define MODULE_NAME	"exynos-smfc"

struct device;
struct video_device;

struct smfc_image_format {
	const char	*description;
	__u32		v4l2_pixfmt;
	u32		regcfg;
	unsigned char	bpp_buf[3];
	unsigned char	bpp_pix[3];
	unsigned char	num_planes;
	unsigned char	num_buffers;
	unsigned char	chroma_hfactor;
	unsigned char	chroma_vfactor;
};

extern const struct smfc_image_format smfc_image_formats[];

#define SMFC_DEFAULT_OUTPUT_FORMAT	(&smfc_image_formats[1])
#define SMFC_DEFAULT_CAPTURE_FORMAT	(&smfc_image_formats[0])

static inline bool is_jpeg(const struct smfc_image_format *fmt)
{
	return fmt->bpp_buf[0] == 0;
}

/* SMFC specific device capabilities */
#define V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION		BIT(8)
#define V4L2_CAP_EXYNOS_JPEG_B2B_COMPRESSION		BIT(9)
#define V4L2_CAP_EXYNOS_JPEG_HWFC			BIT(10)
#define V4L2_CAP_EXYNOS_JPEG_HWFC_EMBEDDED		BIT(11)
#define V4L2_CAP_EXYNOS_JPEG_MAX_STREAMSIZE		BIT(12)
#define V4L2_CAP_EXYNOS_JPEG_NO_STREAMBASE_ALIGN	BIT(13)
#define V4L2_CAP_EXYNOS_JPEG_NO_IMAGEBASE_ALIGN		BIT(14)
#define V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION_FROM_SOS	BIT(16)
#define V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION_CROP		BIT(17)
#define V4L2_CAP_EXYNOS_JPEG_DOWNSCALING		BIT(18)

struct smfc_device_data {
	u32 device_caps;
	unsigned char burstlenth_bits;
};

#define SMFC_DEV_RUNNING	BIT(0)
#define SMFC_DEV_SUSPENDING	BIT(1)
#define SMFC_DEV_TIMEDOUT	BIT(3)

struct smfc_dev {
	struct v4l2_device v4l2_dev;
	struct video_device *videodev;
	struct v4l2_m2m_dev *m2mdev;
	struct device *dev;
	void __iomem *reg;
	const struct smfc_device_data *devdata;
	spinlock_t flag_lock;
	struct mutex video_device_mutex;
	struct delayed_work timeout_work;
	wait_queue_head_t idle_wq;
	int device_id;
	u32 hwver;
	u32 flags;

	struct clk *clk_gate;
	struct clk *clk_gate2;
};

#define SMFC_CTX_COMPRESS	BIT(0)
#define SMFC_CTX_B2B_COMPRESS	BIT(1)

static inline bool smfc_is_capable(const struct smfc_dev *smfc, u32 capability)
{
	return (smfc->devdata->device_caps & capability) == capability;
}

struct smfc_decomp_htable {
	struct {
		union {
			u8 code[SMFC_NUM_HCODE];
			u32 code32[SMFC_NUM_HCODE / 4];
		};
		union {
			u8 value[SMFC_NUM_DC_HVAL];
			u32 value32[SMFC_NUM_DC_HVAL / 4];
		};
	} dc[2];
	struct {
		union {
			u8 code[SMFC_NUM_HCODE];
			u32 code32[SMFC_NUM_HCODE / 4];
		};
		union {
			u8 value[SMFC_NUM_AC_HVAL];
			u32 value32[SMFC_NUM_AC_HVAL / 4];
		};
	} ac[2];

	struct {
		unsigned char idx_dc;
		unsigned char idx_ac;
	} compsel[SMFC_MAX_NUM_COMP];
};

#define INVALID_QTBLIDX 0xFF
struct smfc_decomp_qtable {
	u8 table[SMFC_MAX_QTBL_COUNT][SMFC_MCU_SIZE];
	char compsel[SMFC_MAX_QTBL_COUNT];
};

struct smfc_crop {
	u32 width;
	u32 height;
	u32 po[SMFC_MAX_NUM_COMP];
	u32 so[SMFC_MAX_NUM_COMP];
};

struct smfc_ctx {
	struct v4l2_fh fh;
	struct v4l2_ctrl_handler v4l2_ctrlhdlr;
	struct smfc_dev *smfc;
	ktime_t ktime_beg;
	u32 flags;
	const struct smfc_image_format *img_fmt;
	__u32 width;
	__u32 height;

	struct smfc_crop crop;

	/* Compression settings */
	unsigned char chroma_hfactor;
	unsigned char chroma_vfactor;
	unsigned char restart_interval;
	unsigned char quality_factor;
	struct v4l2_ctrl *ctrl_qtbl2;
	__u32 thumb_width;
	__u32 thumb_height;
	unsigned char thumb_quality_factor;

	/* Decompression settings */
	struct smfc_decomp_qtable *quantizer_tables;
	struct smfc_decomp_htable *huffman_tables;
	unsigned char stream_hfactor;
	unsigned char stream_vfactor;
	unsigned char num_components;
	unsigned int offset_of_sos;
	__u16 stream_width;
	__u16 stream_height;
};

extern const struct v4l2_ioctl_ops smfc_v4l2_ioctl_ops;

static inline struct smfc_ctx *v4l2_fh_to_smfc_ctx(struct v4l2_fh *fh)
{
	return container_of(fh, struct smfc_ctx, fh);
}

static inline struct smfc_ctx *smfc_file_to_ctx(struct file *filp)
{
	return v4l2_fh_to_smfc_ctx(file_to_v4l2_fh(filp));
}

static inline u32 smfc_config_ctxflag(struct smfc_ctx *ctx, u32 flag, bool set)
{
	u32 prevflags = ctx->flags;

	ctx->flags = set ? (ctx->flags | flag) : (ctx->flags & ~flag);
	return prevflags;
}

static inline bool smfc_is_compressed_type(struct smfc_ctx *ctx, __u32 type)
{
	return (!(ctx->flags & SMFC_CTX_COMPRESS)) == V4L2_TYPE_IS_OUTPUT(type);
}

int smfc_init_controls(struct smfc_dev *smfc, struct v4l2_ctrl_handler *hdlr);
int smfc_parse_jpeg_header(struct smfc_ctx *ctx, struct vb2_buffer *vb);

void smfc_hwconfigure_tables(struct smfc_ctx *ctx,
			     unsigned int qfactor, const u8 qtbl[]);
void smfc_hwconfigure_tables_for_decompression(struct smfc_ctx *ctx);
void smfc_hwconfigure_image(struct smfc_ctx *ctx,
			    unsigned int hfactor, unsigned int vfactor);
void smfc_hwconfigure_start(struct smfc_ctx *ctx, unsigned int rst_int);
void smfc_hwconfigure_2nd_tables(struct smfc_ctx *ctx, unsigned int qfactor);
void smfc_hwconfigure_2nd_image(struct smfc_ctx *ctx);
bool smfc_hwstatus_okay(struct smfc_dev *smfc, struct smfc_ctx *ctx);
void smfc_hwconfigure_reset(struct smfc_dev *smfc);
void smfc_dump_registers(struct smfc_dev *smfc);

static inline u32 smfc_get_streamsize(struct smfc_dev *smfc)
{
	return readl_relaxed(smfc->reg + REG_MAIN_STREAM_SIZE);
}

static inline u32 smfc_get_2nd_streamsize(struct smfc_dev *smfc)
{
	return readl_relaxed(smfc->reg + REG_SEC_STREAM_SIZE);
}

#endif /* _MEDIA_EXYNOS_SMFC_H_ */
