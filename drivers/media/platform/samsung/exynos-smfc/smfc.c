// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2015 Samsung Electronics Co., Ltd.
 *		http://www.samsung.com
 *
 * Main driver for Samsung Exynos SMFC (Still MFC / Hardware JPEG Codec).
 * Ported from LineageOS/android_kernel_samsung_exynos9820 (lineage-20).
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-v4l2.h>

#include "smfc.h"

#define SMFC_JOB_TIMEOUT_JIFFIES	(2 * HZ)

static unsigned int probe_stage = 6;
module_param(probe_stage, uint, 0444);
MODULE_PARM_DESC(probe_stage,
		 "Diagnostic probe bisect stage (0=v4l2_only, 1=pm_only, 2=hwver_active, 3=hwver_put, 4=irq, 5=v4l2_no_reg, 6=full)");

static bool block_open;
module_param(block_open, bool, 0644);
MODULE_PARM_DESC(block_open, "Diagnostic: fail exynos_smfc_open with -EBUSY");

static unsigned long mscl_rate_hz;
module_param(mscl_rate_hz, ulong, 0444);
MODULE_PARM_DESC(mscl_rate_hz,
		 "Diagnostic: override dout_cmu_g2d_mscl rate (Hz) before hwver");

static unsigned long g2d_rate_hz;
module_param(g2d_rate_hz, ulong, 0444);
MODULE_PARM_DESC(g2d_rate_hz,
		 "Diagnostic: override dout_cmu_g2d_g2d rate (Hz) before hwver");

static bool clear_g2d_hwacg;
module_param(clear_g2d_hwacg, bool, 0644);
MODULE_PARM_DESC(clear_g2d_hwacg,
		 "Diagnostic: clear CMU_G2D controller option HWACG bits and SYSREG DRCG");

static bool clear_busc_hwacg;
module_param(clear_busc_hwacg, bool, 0644);
MODULE_PARM_DESC(clear_busc_hwacg,
		 "Diagnostic: clear CMU_BUSC option/LHM_ACEL_D2_G2D HWACG and SYSREG_BUSC DRCG");

static int force_coherent = -1;
module_param(force_coherent, int, 0444);
MODULE_PARM_DESC(force_coherent,
		 "Diagnostic: override dev dma_coherent (-1=DT, 0=non-coherent, 1=coherent)");

static bool dump_g2d_regs;
module_param(dump_g2d_regs, bool, 0644);
MODULE_PARM_DESC(dump_g2d_regs,
		 "Diagnostic: dump CMU_G2D, SYSREG_G2D, CMU_BUSC, SYSMMU_G2D2, and DMA addrs");

static bool skip_hw_start;
module_param(skip_hw_start, bool, 0644);
MODULE_PARM_DESC(skip_hw_start,
		 "Diagnostic: skip SMFC hardware START/DMA and complete V4L2 M2M job cleanly");

static bool poll_no_irq;
module_param(poll_no_irq, bool, 0444);
MODULE_PARM_DESC(poll_no_irq,
		 "Diagnostic: do not request GIC SPI 267; poll REG_MAIN_INT_STATUS instead");

static bool keep_rpm_on;
module_param(keep_rpm_on, bool, 0444);
MODULE_PARM_DESC(keep_rpm_on,
		 "Diagnostic: hold smfc runtime PM active permanently from probe to remove");

static bool smfc_diag_rpm_held;
static bool smfc_diag_fake_done;
static bool smfc_diag_poll_done;

static void smfc_diag_dump_nonzero(struct device *dev, const char *label,
				   phys_addr_t phys, u32 start_off, u32 end_off)
{
	void __iomem *base = ioremap(phys, end_off + 4);
	u32 off;

	if (!base) {
		dev_warn(dev, "diag %s: ioremap(%pa) failed\n", label, &phys);
		return;
	}
	for (off = start_off; off <= end_off; off += 4) {
		u32 val = readl(base + off);

		if (val)
			dev_info(dev, "diag %s[%#05x] = %#010x\n",
				 label, off, val);
	}
	iounmap(base);
}

static void smfc_diag_apply_hwacg(struct device *dev, bool log)
{
	if (clear_g2d_hwacg) {
		void __iomem *cmu = ioremap(0x18a00000, 0x1000);
		void __iomem *sysreg = ioremap(0x18ae0000, 0x200);

		if (cmu) {
			u32 opt = readl(cmu + 0x0800);

			writel(opt & ~GENMASK(31, 24), cmu + 0x0800);
			if (log)
				dev_info(dev, "Diagnostic CMU_G2D opt %08x -> %08x\n",
					 opt, readl(cmu + 0x0800));
			iounmap(cmu);
		}
		if (sysreg) {
			u32 drcg = readl(sysreg + 0x0104);

			writel(0, sysreg + 0x0104);
			if (log)
				dev_info(dev, "Diagnostic SYSREG_G2D drcg %08x -> %08x\n",
					 drcg, readl(sysreg + 0x0104));
			iounmap(sysreg);
		}
	}

	if (clear_busc_hwacg) {
		void __iomem *busc = ioremap(0x1a200000, 0x2100);
		void __iomem *sysreg_busc = ioremap(0x1a220000, 0x200);

		if (busc) {
			u32 opt = readl(busc + 0x0800);
			u32 lhm = readl(busc + 0x204c);

			writel(opt & ~GENMASK(31, 24), busc + 0x0800);
			writel((lhm | BIT(21)) & ~BIT(28), busc + 0x204c);
			if (log)
				dev_info(dev, "Diagnostic CMU_BUSC opt %08x->%08x lhm_d2_g2d %08x->%08x\n",
					 opt, readl(busc + 0x0800),
					 lhm, readl(busc + 0x204c));
			iounmap(busc);
		}
		if (sysreg_busc) {
			u32 drcg = readl(sysreg_busc + 0x0104);

			writel(0, sysreg_busc + 0x0104);
			if (log)
				dev_info(dev, "Diagnostic SYSREG_BUSC drcg %08x -> %08x\n",
					 drcg, readl(sysreg_busc + 0x0104));
			iounmap(sysreg_busc);
		}
	}
}

static void smfc_finish_active_job(struct smfc_dev *smfc,
				   enum vb2_buffer_state state,
				   u32 streamsize, u32 thumb_streamsize)
{
	struct smfc_ctx *ctx = v4l2_m2m_get_curr_priv(smfc->m2mdev);

	if (ctx) {
		struct vb2_v4l2_buffer *vb;

		vb = v4l2_m2m_dst_buf_remove(ctx->fh.m2m_ctx);
		if (vb) {
			if (state == VB2_BUF_STATE_DONE &&
			    (ctx->flags & SMFC_CTX_COMPRESS)) {
				vb2_set_plane_payload(&vb->vb2_buf, 0,
						      streamsize);
				if (ctx->flags & SMFC_CTX_B2B_COMPRESS)
					vb2_set_plane_payload(&vb->vb2_buf, 1,
							      thumb_streamsize);
			}
			v4l2_m2m_buf_done(vb, state);
		}

		vb = v4l2_m2m_src_buf_remove(ctx->fh.m2m_ctx);
		if (vb)
			v4l2_m2m_buf_done(vb, state);

		v4l2_m2m_job_finish(smfc->m2mdev, ctx->fh.m2m_ctx);
	} else {
		dev_warn(smfc->dev,
			 "Codec job completed without active context\n");
	}

	wake_up_all(&smfc->idle_wq);
}

static void smfc_complete_hw_job(struct smfc_dev *smfc, bool synth_ok)
{
	struct smfc_ctx *ctx;
	enum vb2_buffer_state state = VB2_BUF_STATE_DONE;
	u32 streamsize = synth_ok ? 64 : smfc_get_streamsize(smfc);
	u32 thumb_streamsize = synth_ok ? 0 : smfc_get_2nd_streamsize(smfc);

	ctx = v4l2_m2m_get_curr_priv(smfc->m2mdev);
	if (!synth_ok && !smfc_hwstatus_okay(smfc, ctx)) {
		smfc_dump_registers(smfc);
		smfc_hwconfigure_reset(smfc);
		state = VB2_BUF_STATE_ERROR;
	}

	pm_runtime_put(smfc->dev);
	smfc_finish_active_job(smfc, state, streamsize, thumb_streamsize);
}

static irqreturn_t exynos_smfc_irq_thread(int irq, void *priv)
{
	struct smfc_dev *smfc = priv;
	unsigned long flags;

	spin_lock_irqsave(&smfc->flag_lock, flags);
	if (smfc->flags & SMFC_DEV_TIMEDOUT) {
		spin_unlock_irqrestore(&smfc->flag_lock, flags);
		return IRQ_HANDLED;
	}
	if (!(smfc->flags & SMFC_DEV_RUNNING)) {
		spin_unlock_irqrestore(&smfc->flag_lock, flags);
		dev_warn(smfc->dev, "Spurious SMFC interrupt while idle\n");
		return IRQ_HANDLED;
	}
	smfc->flags &= ~SMFC_DEV_RUNNING;
	spin_unlock_irqrestore(&smfc->flag_lock, flags);

	cancel_delayed_work(&smfc->timeout_work);
	smfc_complete_hw_job(smfc, false);

	return IRQ_HANDLED;
}

static void smfc_timeout_work(struct work_struct *work)
{
	struct smfc_dev *smfc = container_of(work, struct smfc_dev,
					     timeout_work.work);
	unsigned long flags;
	bool synth_ok = false;
	bool poll_ok = false;

	spin_lock_irqsave(&smfc->flag_lock, flags);
	if (!(smfc->flags & SMFC_DEV_RUNNING)) {
		spin_unlock_irqrestore(&smfc->flag_lock, flags);
		return;
	}
	synth_ok = smfc_diag_fake_done;
	poll_ok = smfc_diag_poll_done;
	smfc_diag_fake_done = false;
	smfc_diag_poll_done = false;
	if (!synth_ok && !poll_ok)
		smfc->flags |= SMFC_DEV_TIMEDOUT;
	smfc->flags &= ~SMFC_DEV_RUNNING;
	spin_unlock_irqrestore(&smfc->flag_lock, flags);

	if (synth_ok || poll_ok) {
		smfc_complete_hw_job(smfc, synth_ok);
		return;
	}

	dev_err(smfc->dev, "Hardware JPEG job timed out\n");
	smfc_dump_registers(smfc);
	smfc_hwconfigure_reset(smfc);

	pm_runtime_put(smfc->dev);
	smfc_finish_active_job(smfc, VB2_BUF_STATE_ERROR, 0, 0);

	spin_lock_irqsave(&smfc->flag_lock, flags);
	smfc->flags &= ~SMFC_DEV_TIMEDOUT;
	spin_unlock_irqrestore(&smfc->flag_lock, flags);
}

static u32 smfc_queue_jpeg_size(const struct smfc_ctx *ctx)
{
	u64 bytes;

	if (!ctx->width || !ctx->height)
		return SZ_64K;

	bytes = (u64)ctx->width * ctx->height * 2 + SZ_4K;
	return (u32)clamp_t(u64, ALIGN(bytes, PAGE_SIZE), PAGE_SIZE, SZ_64M);
}

static int smfc_vb2_queue_setup(struct vb2_queue *vq, unsigned int *num_buffers,
				unsigned int *num_planes, unsigned int sizes[],
				struct device *alloc_devs[])
{
	struct smfc_ctx *ctx = vb2_get_drv_priv(vq);
	unsigned int expected_planes;
	unsigned int expected_sizes[VIDEO_MAX_PLANES] = {};
	unsigned int i;

	if (!(ctx->flags & SMFC_CTX_COMPRESS) && *num_buffers > 1) {
		dev_info(ctx->smfc->dev,
			 "Decompression limits buffer count to 1\n");
		*num_buffers = 1;
	}

	if (smfc_is_compressed_type(ctx, vq->type)) {
		u32 jsz = smfc_queue_jpeg_size(ctx);

		expected_planes = (ctx->flags & SMFC_CTX_B2B_COMPRESS) ? 2 : 1;
		expected_sizes[0] = jsz;
		expected_sizes[1] = jsz;
	} else {
		unsigned int base_planes = ctx->img_fmt->num_buffers;

		for (i = 0; i < base_planes; i++) {
			expected_sizes[i] =
				(ctx->width * ctx->height *
				 ctx->img_fmt->bpp_buf[i]) / 8;
		}
		if (ctx->flags & SMFC_CTX_B2B_COMPRESS) {
			for (i = 0; i < base_planes; i++) {
				expected_sizes[base_planes + i] =
					(ctx->thumb_width * ctx->thumb_height *
					 ctx->img_fmt->bpp_buf[i]) / 8;
			}
			expected_planes = base_planes * 2;
		} else {
			expected_planes = base_planes;
		}
	}

	if (*num_planes) {
		if (*num_planes != expected_planes)
			return -EINVAL;
		for (i = 0; i < *num_planes; i++) {
			if (sizes[i] < expected_sizes[i])
				return -EINVAL;
		}
		return 0;
	}

	*num_planes = expected_planes;
	for (i = 0; i < expected_planes; i++) {
		sizes[i] = expected_sizes[i];
		alloc_devs[i] = ctx->smfc->dev;
	}

	return 0;
}

static int smfc_vb2_buf_prepare(struct vb2_buffer *vb)
{
	struct smfc_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	unsigned long payload = (unsigned long)ctx->width * ctx->height;
	unsigned int i;

	if (V4L2_TYPE_IS_OUTPUT(vb->vb2_queue->type)) {
		if (!(ctx->flags & SMFC_CTX_COMPRESS))
			return smfc_parse_jpeg_header(ctx, vb);

		for (i = 0; i < ctx->img_fmt->num_buffers; i++) {
			unsigned long req =
				(payload * ctx->img_fmt->bpp_buf[i]) / 8;

			if (vb2_get_plane_payload(vb, i) < req) {
				dev_err(ctx->smfc->dev,
					"Too small payload[%u]=%lu (req %lu)\n",
					i, vb2_get_plane_payload(vb, i), req);
				return -EINVAL;
			}
		}
	} else if (!(ctx->flags & SMFC_CTX_COMPRESS)) {
		for (i = 0; i < ctx->img_fmt->num_buffers; i++) {
			unsigned long req =
				(payload * ctx->img_fmt->bpp_buf[i]) / 8;

			if (vb2_plane_size(vb, i) < req)
				return -EINVAL;
			vb2_set_plane_payload(vb, i, req);
		}
	}

	return 0;
}

static void smfc_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct smfc_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);

	v4l2_m2m_buf_queue(ctx->fh.m2m_ctx, to_vb2_v4l2_buffer(vb));
}

static void smfc_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct smfc_ctx *ctx = vb2_get_drv_priv(vq);
	struct vb2_v4l2_buffer *vb;

	if (V4L2_TYPE_IS_OUTPUT(vq->type)) {
		while ((vb = v4l2_m2m_src_buf_remove(ctx->fh.m2m_ctx)))
			v4l2_m2m_buf_done(vb, VB2_BUF_STATE_ERROR);
	} else {
		while ((vb = v4l2_m2m_dst_buf_remove(ctx->fh.m2m_ctx)))
			v4l2_m2m_buf_done(vb, VB2_BUF_STATE_ERROR);
	}
}

static const struct vb2_ops smfc_vb2_ops = {
	.queue_setup	= smfc_vb2_queue_setup,
	.buf_prepare	= smfc_vb2_buf_prepare,
	.buf_queue	= smfc_vb2_buf_queue,
	.stop_streaming	= smfc_vb2_stop_streaming,
};

static int smfc_init_vq(struct smfc_ctx *ctx, struct vb2_queue *vq, __u32 type)
{
	memset(vq, 0, sizeof(*vq));
	vq->type = type;
	vq->io_modes = VB2_MMAP | VB2_USERPTR | VB2_DMABUF;
	vq->ops = &smfc_vb2_ops;
	vq->mem_ops = &vb2_dma_contig_memops;
	vq->drv_priv = ctx;
	vq->buf_struct_size = sizeof(struct v4l2_m2m_buffer);
	vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	vq->lock = &ctx->smfc->video_device_mutex;
	vq->dev = ctx->smfc->dev;

	return vb2_queue_init(vq);
}

static int smfc_queue_init(void *priv, struct vb2_queue *src_vq,
			   struct vb2_queue *dst_vq)
{
	struct smfc_ctx *ctx = priv;
	int ret;

	ret = smfc_init_vq(ctx, src_vq, V4L2_BUF_TYPE_VIDEO_OUTPUT);
	if (ret)
		return ret;

	return smfc_init_vq(ctx, dst_vq, V4L2_BUF_TYPE_VIDEO_CAPTURE);
}

static int exynos_smfc_open(struct file *filp)
{
	struct smfc_dev *smfc = video_drvdata(filp);
	struct smfc_ctx *ctx;
	int ret;

	if (block_open)
		return -EBUSY;

	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	ctx->smfc = smfc;
	v4l2_fh_init(&ctx->fh, smfc->videodev);

	ret = smfc_init_controls(smfc, &ctx->v4l2_ctrlhdlr);
	if (ret)
		goto err_control;

	ctx->fh.ctrl_handler = &ctx->v4l2_ctrlhdlr;
	ctx->fh.m2m_ctx = v4l2_m2m_ctx_init(smfc->m2mdev, ctx, smfc_queue_init);
	if (IS_ERR(ctx->fh.m2m_ctx)) {
		ret = PTR_ERR(ctx->fh.m2m_ctx);
		dev_err(smfc->dev, "Failed(%d) to init m2m_ctx\n", ret);
		goto err_m2m_ctx_init;
	}

	v4l2_fh_add(&ctx->fh, filp);
	filp->private_data = &ctx->fh;

	ctx->img_fmt = SMFC_DEFAULT_OUTPUT_FORMAT;
	ctx->width = SMFC_MIN_WIDTH << ctx->img_fmt->chroma_hfactor;
	ctx->height = SMFC_MIN_HEIGHT << ctx->img_fmt->chroma_vfactor;
	ctx->crop.width = ctx->width;
	ctx->crop.height = ctx->height;
	ctx->chroma_hfactor = ctx->img_fmt->chroma_hfactor;
	ctx->chroma_vfactor = ctx->img_fmt->chroma_vfactor;
	ctx->flags |= SMFC_CTX_COMPRESS;
	ctx->quality_factor = 96;
	ctx->restart_interval = 0;
	ctx->thumb_quality_factor = 50;

	return 0;

err_m2m_ctx_init:
	v4l2_ctrl_handler_free(&ctx->v4l2_ctrlhdlr);
err_control:
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx);
	return ret;
}

static int exynos_smfc_release(struct file *filp)
{
	struct smfc_ctx *ctx = smfc_file_to_ctx(filp);

	v4l2_m2m_ctx_release(ctx->fh.m2m_ctx);
	v4l2_ctrl_handler_free(&ctx->v4l2_ctrlhdlr);
	v4l2_fh_del(&ctx->fh, filp);
	v4l2_fh_exit(&ctx->fh);

	kfree(ctx->quantizer_tables);
	kfree(ctx->huffman_tables);
	kfree(ctx);

	return 0;
}

static const struct v4l2_file_operations smfc_v4l2_fops = {
	.owner		= THIS_MODULE,
	.open		= exynos_smfc_open,
	.release	= exynos_smfc_release,
	.poll		= v4l2_m2m_fop_poll,
	.unlocked_ioctl	= video_ioctl2,
	.mmap		= v4l2_m2m_fop_mmap,
};

static void smfc_m2m_device_run(void *priv)
{
	struct smfc_ctx *ctx = priv;
	struct smfc_dev *smfc = ctx->smfc;
	unsigned long flags;
	int ret;

	ret = pm_runtime_resume_and_get(smfc->dev);
	if (ret < 0) {
		dev_err(smfc->dev, "Failed to runtime resume (%d)\n", ret);
		goto err_pm;
	}

	smfc_diag_apply_hwacg(smfc->dev, false);

	if (dump_g2d_regs) {
		struct vb2_v4l2_buffer *src_vb = v4l2_m2m_next_src_buf(ctx->fh.m2m_ctx);
		struct vb2_v4l2_buffer *dst_vb = v4l2_m2m_next_dst_buf(ctx->fh.m2m_ctx);
		dma_addr_t src_dma = src_vb ? vb2_dma_contig_plane_dma_addr(&src_vb->vb2_buf, 0) : 0;
		dma_addr_t dst_dma = dst_vb ? vb2_dma_contig_plane_dma_addr(&dst_vb->vb2_buf, 0) : 0;
		void __iomem *mmu = ioremap(0x18b90000, 0x8020);
		void __iomem *cmu = ioremap(0x18a00000, 0x1000);
		void __iomem *sysreg = ioremap(0x18ae0000, 0x200);

		dev_info(smfc->dev,
			 "diag run: src_dma=%pad dst_dma=%pad mmu(ctrl=%08x cfg=%08x st=%08x pt=%08x vm=%08x) opt=%08x drcg=%08x\n",
			 &src_dma, &dst_dma,
			 mmu ? readl(mmu + 0x000) : 0,
			 mmu ? readl(mmu + 0x004) : 0,
			 mmu ? readl(mmu + 0x008) : 0,
			 mmu ? readl(mmu + 0x00c) : 0,
			 mmu ? readl(mmu + 0x8000) : 0,
			 cmu ? readl(cmu + 0x0800) : 0,
			 sysreg ? readl(sysreg + 0x0104) : 0);
		if (mmu)
			iounmap(mmu);
		if (cmu)
			iounmap(cmu);
		if (sysreg)
			iounmap(sysreg);
	}

	smfc_hwconfigure_reset(smfc);

	if (ctx->flags & SMFC_CTX_COMPRESS) {
		smfc_hwconfigure_tables(ctx, ctx->quality_factor,
					ctx->ctrl_qtbl2->p_cur.p_u8);
		smfc_hwconfigure_image(ctx, ctx->chroma_hfactor,
				       ctx->chroma_vfactor);
		if (ctx->flags & SMFC_CTX_B2B_COMPRESS) {
			smfc_hwconfigure_2nd_tables(ctx,
						    ctx->thumb_quality_factor);
			smfc_hwconfigure_2nd_image(ctx);
		}
	} else {
		if (ctx->stream_width != ctx->width ||
		    ctx->stream_height != ctx->height) {
			dev_err(smfc->dev,
				"JPEG dimensions %ux%u do not match output %ux%u\n",
				ctx->stream_width, ctx->stream_height,
				ctx->width, ctx->height);
			goto err_hw;
		}

		smfc_hwconfigure_image(ctx, ctx->stream_hfactor,
				       ctx->stream_vfactor);
		smfc_hwconfigure_tables_for_decompression(ctx);
	}

	spin_lock_irqsave(&smfc->flag_lock, flags);
	smfc->flags |= SMFC_DEV_RUNNING;
	smfc_diag_fake_done = skip_hw_start;
	smfc_diag_poll_done = false;
	spin_unlock_irqrestore(&smfc->flag_lock, flags);

	if (skip_hw_start) {
		schedule_delayed_work(&smfc->timeout_work, 0);
		return;
	}

	ctx->ktime_beg = ktime_get();
	smfc_hwconfigure_start(ctx, ctx->restart_interval);

	if (poll_no_irq) {
		u32 status = 0;

		readl_poll_timeout_atomic(smfc->reg + REG_MAIN_INT_STATUS,
					  status, status != 0, 10, 50000);
		spin_lock_irqsave(&smfc->flag_lock, flags);
		smfc_diag_poll_done = true;
		spin_unlock_irqrestore(&smfc->flag_lock, flags);
		schedule_delayed_work(&smfc->timeout_work, 0);
		return;
	}

	schedule_delayed_work(&smfc->timeout_work, SMFC_JOB_TIMEOUT_JIFFIES);

	return;

err_hw:
	pm_runtime_put(smfc->dev);
err_pm:
	smfc_finish_active_job(smfc, VB2_BUF_STATE_ERROR, 0, 0);
}

static void smfc_m2m_job_abort(void *priv)
{
}

static const struct v4l2_m2m_ops smfc_m2m_ops = {
	.device_run	= smfc_m2m_device_run,
	.job_abort	= smfc_m2m_job_abort,
};

static int smfc_init_v4l2(struct device *dev, struct smfc_dev *smfc)
{
	struct video_device *vdev;
	int ret;

	strscpy(smfc->v4l2_dev.name, "exynos-smfc", sizeof(smfc->v4l2_dev.name));
	ret = v4l2_device_register(dev, &smfc->v4l2_dev);
	if (ret) {
		dev_err(dev, "Failed to register v4l2 device (%d)\n", ret);
		return ret;
	}

	vdev = video_device_alloc();
	if (!vdev) {
		ret = -ENOMEM;
		goto err_videodev_alloc;
	}
	smfc->videodev = vdev;

	if (smfc->device_id < 0)
		strscpy(vdev->name, MODULE_NAME, sizeof(vdev->name));
	else
		scnprintf(vdev->name, sizeof(vdev->name), "%s.%d",
			  MODULE_NAME, smfc->device_id);

	mutex_init(&smfc->video_device_mutex);

	vdev->fops = &smfc_v4l2_fops;
	vdev->ioctl_ops = &smfc_v4l2_ioctl_ops;
	vdev->release = video_device_release;
	vdev->lock = &smfc->video_device_mutex;
	vdev->vfl_dir = VFL_DIR_M2M;
	vdev->v4l2_dev = &smfc->v4l2_dev;
	vdev->device_caps = V4L2_CAP_STREAMING | V4L2_CAP_VIDEO_M2M |
			    V4L2_CAP_VIDEO_M2M_MPLANE;

	video_set_drvdata(vdev, smfc);

	smfc->m2mdev = v4l2_m2m_init(&smfc_m2m_ops);
	if (IS_ERR(smfc->m2mdev)) {
		ret = PTR_ERR(smfc->m2mdev);
		dev_err(dev, "Failed(%d) to create v4l2_m2m_device\n", ret);
		goto err_m2m_init;
	}

	if (probe_stage != 5) {
		ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
		if (ret < 0) {
			dev_err(dev, "Failed(%d) to register video_device\n",
				ret);
			goto err_register;
		}
	}

	return 0;

err_register:
	v4l2_m2m_release(smfc->m2mdev);
err_m2m_init:
	video_device_release(vdev);
	smfc->videodev = NULL;
err_videodev_alloc:
	v4l2_device_unregister(&smfc->v4l2_dev);
	return ret;
}

static void smfc_deinit_v4l2(struct smfc_dev *smfc)
{
	if (video_is_registered(smfc->videodev))
		video_unregister_device(smfc->videodev);
	else
		video_device_release(smfc->videodev);
	v4l2_m2m_release(smfc->m2mdev);
	v4l2_device_unregister(&smfc->v4l2_dev);
}

static int smfc_init_clock(struct device *dev, struct smfc_dev *smfc)
{
	smfc->clk_gate = devm_clk_get_optional(dev, "gate");
	if (IS_ERR(smfc->clk_gate))
		return dev_err_probe(dev, PTR_ERR(smfc->clk_gate),
				     "Failed to get 'gate' clock\n");

	smfc->clk_gate2 = devm_clk_get_optional(dev, "gate2");
	if (IS_ERR(smfc->clk_gate2))
		return dev_err_probe(dev, PTR_ERR(smfc->clk_gate2),
				     "Failed to get 'gate2' clock\n");

	return 0;
}

static int smfc_enable_clocks(struct smfc_dev *smfc)
{
	int ret;

	ret = clk_prepare_enable(smfc->clk_gate);
	if (ret)
		return ret;

	ret = clk_prepare_enable(smfc->clk_gate2);
	if (ret) {
		clk_disable_unprepare(smfc->clk_gate);
		return ret;
	}

	return 0;
}

static void smfc_disable_clocks(struct smfc_dev *smfc)
{
	clk_disable_unprepare(smfc->clk_gate2);
	clk_disable_unprepare(smfc->clk_gate);
}

static int smfc_find_hw_version(struct device *dev, struct smfc_dev *smfc)
{
	int ret;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0) {
		dev_err(dev, "Failed(%d) to resume for HW version read\n", ret);
		return ret;
	}

	smfc->hwver = readl(smfc->reg + REG_IP_VERSION_NUMBER);

	if (mscl_rate_hz && !IS_ERR_OR_NULL(smfc->clk_gate)) {
		struct clk *mscl_user = clk_get_parent(smfc->clk_gate);
		struct clk *dout_mscl = mscl_user ? clk_get_parent(mscl_user) : NULL;
		unsigned long before = clk_get_rate(smfc->clk_gate);
		int rret = dout_mscl ? clk_set_rate(dout_mscl, mscl_rate_hz) : -ENOENT;
		unsigned long after = clk_get_rate(smfc->clk_gate);

		dev_info(dev, "Diagnostic mscl_rate_hz=%lu ret=%d rate %lu -> %lu\n",
			 mscl_rate_hz, rret, before, after);
	}

	if (g2d_rate_hz) {
		struct device_node *cmu_np = of_find_compatible_node(NULL, NULL,
								     "samsung,exynos9820-cmu-g2d");
		struct clk *clk_g2d = cmu_np ? of_clk_get_by_name(cmu_np, "g2d") : ERR_PTR(-ENODEV);

		if (!IS_ERR(clk_g2d)) {
			unsigned long before = clk_get_rate(clk_g2d);
			int rret = clk_set_rate(clk_g2d, g2d_rate_hz);
			unsigned long after = clk_get_rate(clk_g2d);

			dev_info(dev, "Diagnostic g2d_rate_hz=%lu ret=%d rate %lu -> %lu\n",
				 g2d_rate_hz, rret, before, after);
			clk_put(clk_g2d);
		} else {
			dev_warn(dev, "Diagnostic g2d_rate_hz lookup failed (%ld)\n",
				 PTR_ERR(clk_g2d));
		}
		of_node_put(cmu_np);
	}

	smfc_diag_apply_hwacg(dev, true);

	if (dump_g2d_regs) {
		void __iomem *cmu = ioremap(0x18a00000, 0x2200);
		void __iomem *sysreg = ioremap(0x18ae0000, 0x200);
		void __iomem *mmu = ioremap(0x18b90000, 0x8020);
		void __iomem *busc = ioremap(0x1a200000, 0x2100);
		void __iomem *sysreg_busc = ioremap(0x1a220000, 0x200);
		void __iomem *bts = ioremap(0x1b100000, 0x100);
		void __iomem *sysreg_fsys1 = ioremap(0x13c10000, 0x800);

		if (cmu && sysreg) {
			dev_info(dev,
				 "CMU_G2D: mux_g2d=%08x mux_mscl=%08x opt=%08x busp=%08x cmu_pclk=%08x btm_aclk=%08x jpeg=%08x lhm_p=%08x lhs_d2=%08x qe_aclk=%08x smmu_d2=%08x sysreg_p=%08x xiu_d=%08x SYSREG_DRCG=%08x\n",
				 readl(cmu + 0x0100), readl(cmu + 0x0120),
				 readl(cmu + 0x0800), readl(cmu + 0x1804),
				 readl(cmu + 0x2000), readl(cmu + 0x2078),
				 readl(cmu + 0x2088), readl(cmu + 0x2090),
				 readl(cmu + 0x209c), readl(cmu + 0x20c4),
				 readl(cmu + 0x20f0), readl(cmu + 0x20f4),
				 readl(cmu + 0x20fc), readl(sysreg + 0x0104));
		}
		if (busc && sysreg_busc && bts && sysreg_fsys1) {
			dev_info(dev,
				 "BUSC: opt=%08x lhm_d2_g2d=%08x drcg=%08x | BTS_G2D2: con=%08x rcon=%08x wcon=%08x | FSYS1+700=%08x\n",
				 readl(busc + 0x0800), readl(busc + 0x204c),
				 readl(sysreg_busc + 0x0104),
				 readl(bts + 0x000), readl(bts + 0x020),
				 readl(bts + 0x040),
				 readl(sysreg_fsys1 + 0x700));
		}
		if (mmu) {
			dev_info(dev,
				 "SYSMMU_G2D2: ctrl=%08x cfg=%08x st=%08x pt=%08x ver=%08x capa0=%08x capa1=%08x vm=%08x\n",
				 readl(mmu + 0x000), readl(mmu + 0x004),
				 readl(mmu + 0x008), readl(mmu + 0x00c),
				 readl(mmu + 0x034), readl(mmu + 0x870),
				 readl(mmu + 0x874), readl(mmu + 0x8000));
		}
		if (cmu)
			iounmap(cmu);
		if (sysreg)
			iounmap(sysreg);
		if (mmu)
			iounmap(mmu);
		if (busc)
			iounmap(busc);
		if (sysreg_busc)
			iounmap(sysreg_busc);
		if (bts)
			iounmap(bts);
		if (sysreg_fsys1)
			iounmap(sysreg_fsys1);

		smfc_diag_dump_nonzero(dev, "SYSREG_G2D", 0x18ae0000, 0x0, 0xffc);
		smfc_diag_dump_nonzero(dev, "CMU_G2D_QCH", 0x18a03000, 0x0, 0x80);
		smfc_diag_dump_nonzero(dev, "CMU_G2D_DBG", 0x18a07000, 0x0, 0x80);
		smfc_diag_dump_nonzero(dev, "SYSREG_BUSC", 0x1a220000, 0x0, 0xffc);
	}

	if (probe_stage == 2 || keep_rpm_on)
		smfc_diag_rpm_held = true;
	else
		pm_runtime_put_sync(dev);

	return 0;
}

static const struct smfc_device_data smfc_8890_data = {
	.device_caps = V4L2_CAP_EXYNOS_JPEG_B2B_COMPRESSION |
		       V4L2_CAP_EXYNOS_JPEG_HWFC |
		       V4L2_CAP_EXYNOS_JPEG_NO_STREAMBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_NO_IMAGEBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION,
	.burstlenth_bits = 4, /* 16 bytes: 1 burst */
};

static const struct smfc_device_data smfc_7870_data = {
	.device_caps = V4L2_CAP_EXYNOS_JPEG_B2B_COMPRESSION |
		       V4L2_CAP_EXYNOS_JPEG_NO_STREAMBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_NO_IMAGEBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION,
	.burstlenth_bits = 4,
};

static const struct smfc_device_data smfc_7420_data = {
	.device_caps = V4L2_CAP_EXYNOS_JPEG_NO_STREAMBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_NO_IMAGEBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION |
		       V4L2_CAP_EXYNOS_JPEG_DOWNSCALING |
		       V4L2_CAP_EXYNOS_JPEG_DECOMPRESSION_CROP,
	.burstlenth_bits = 5,
};

static const struct smfc_device_data smfc_3475_data = {
	.device_caps = V4L2_CAP_EXYNOS_JPEG_NO_STREAMBASE_ALIGN |
		       V4L2_CAP_EXYNOS_JPEG_NO_IMAGEBASE_ALIGN,
	.burstlenth_bits = 5,
};

static const struct of_device_id exynos_smfc_match[] = {
	{ .compatible = "samsung,exynos-jpeg", .data = &smfc_3475_data },
	{ .compatible = "samsung,exynos8890-jpeg", .data = &smfc_8890_data },
	{ .compatible = "samsung,exynos7870-jpeg", .data = &smfc_7870_data },
	{ .compatible = "samsung,exynos7420-jpeg", .data = &smfc_7420_data },
	{ .compatible = "samsung,exynos3475-jpeg", .data = &smfc_3475_data },
	{},
};
MODULE_DEVICE_TABLE(of, exynos_smfc_match);

static int exynos_smfc_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct smfc_dev *smfc;
	int irq;
	int ret;

	smfc = devm_kzalloc(dev, sizeof(*smfc), GFP_KERNEL);
	if (!smfc)
		return -ENOMEM;

	smfc->dev = dev;
	spin_lock_init(&smfc->flag_lock);
	init_waitqueue_head(&smfc->idle_wq);
	INIT_DELAYED_WORK(&smfc->timeout_work, smfc_timeout_work);

	smfc->devdata = of_device_get_match_data(dev);
	if (!smfc->devdata)
		return -ENODEV;

	smfc->device_id = of_alias_get_id(dev->of_node, "jpeg");
	if (smfc->device_id < 0)
		smfc->device_id = -1;

	platform_set_drvdata(pdev, smfc);

	if (probe_stage == 0) {
		ret = smfc_init_v4l2(dev, smfc);
		if (ret < 0)
			return ret;

		dev_info(dev, "Diagnostic stage 0: v4l2_only (/dev/%s)\n",
			 video_device_node_name(smfc->videodev));
		return 0;
	}

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret) {
		dev_err(dev, "Failed to set 32-bit DMA mask (%d)\n", ret);
		return ret;
	}

	if (force_coherent >= 0) {
		dev_assign_dma_coherent(dev, force_coherent > 0);
		dev_info(dev, "Diagnostic force_coherent=%d (dev_dma_coherent=%d)\n",
			 force_coherent, dev_dma_coherent(dev));
	}

	smfc->reg = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(smfc->reg))
		return PTR_ERR(smfc->reg);

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	ret = smfc_init_clock(dev, smfc);
	if (ret)
		return ret;

	pm_runtime_enable(dev);

	if (probe_stage < 2) {
		dev_info(dev, "Diagnostic stage %u: skipping hwver/irq/v4l2\n",
			 probe_stage);
		return 0;
	}

	ret = smfc_find_hw_version(dev, smfc);
	if (ret < 0)
		goto err_pm;

	if (probe_stage < 4) {
		dev_info(dev, "Diagnostic stage %u: hwver v%02x.%02x.%04x (rpm_held=%d)\n",
			 probe_stage, (smfc->hwver >> 24) & 0xff,
			 (smfc->hwver >> 16) & 0xff, smfc->hwver & 0xffff,
			 smfc_diag_rpm_held);
		return 0;
	}

	if (!poll_no_irq) {
		ret = devm_request_threaded_irq(dev, irq, NULL,
						exynos_smfc_irq_thread,
						IRQF_ONESHOT, dev_name(dev),
						smfc);
		if (ret) {
			dev_err(dev, "Failed to request IRQ %d (%d)\n",
				irq, ret);
			goto err_pm;
		}
	} else {
		dev_info(dev, "Diagnostic: poll_no_irq=1 (GIC SPI %d skipped)\n",
			 irq);
	}

	if (probe_stage < 5) {
		dev_info(dev, "Diagnostic stage %u: hwver + irq %d\n",
			 probe_stage, irq);
		return 0;
	}

	ret = smfc_init_v4l2(dev, smfc);
	if (ret < 0)
		goto err_pm;

	if (probe_stage == 5)
		dev_info(dev, "Diagnostic stage 5: v4l2_no_reg (m2m ready, no /dev/video)\n");
	else
		dev_info(dev, "Probed Exynos SMFC JPEG H/W v%02x.%02x.%04x (/dev/%s, block_open=%d)\n",
			 (smfc->hwver >> 24) & 0xff, (smfc->hwver >> 16) & 0xff,
			 smfc->hwver & 0xffff, video_device_node_name(smfc->videodev),
			 block_open);

	return 0;

err_pm:
	if (smfc_diag_rpm_held) {
		smfc_diag_rpm_held = false;
		pm_runtime_put_sync(dev);
	}
	pm_runtime_disable(dev);
	return ret;
}

static void exynos_smfc_remove(struct platform_device *pdev)
{
	struct smfc_dev *smfc = platform_get_drvdata(pdev);

	cancel_delayed_work_sync(&smfc->timeout_work);
	if (smfc->videodev)
		smfc_deinit_v4l2(smfc);
	if (smfc_diag_rpm_held) {
		smfc_diag_rpm_held = false;
		pm_runtime_put_sync(&pdev->dev);
	}
	if (pm_runtime_enabled(&pdev->dev))
		pm_runtime_disable(&pdev->dev);
}

static int __maybe_unused smfc_runtime_suspend(struct device *dev)
{
	struct smfc_dev *smfc = dev_get_drvdata(dev);

	smfc_disable_clocks(smfc);
	return 0;
}

static int __maybe_unused smfc_runtime_resume(struct device *dev)
{
	struct smfc_dev *smfc = dev_get_drvdata(dev);

	return smfc_enable_clocks(smfc);
}

static int __maybe_unused smfc_suspend(struct device *dev)
{
	struct smfc_dev *smfc = dev_get_drvdata(dev);
	int ret;

	ret = wait_event_timeout(smfc->idle_wq,
				 !(smfc->flags & SMFC_DEV_RUNNING),
				 SMFC_JOB_TIMEOUT_JIFFIES);
	if (!ret)
		dev_warn(dev, "Timed out waiting for active SMFC job on suspend\n");

	return pm_runtime_force_suspend(dev);
}

static int __maybe_unused smfc_resume(struct device *dev)
{
	return pm_runtime_force_resume(dev);
}

static const struct dev_pm_ops exynos_smfc_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(smfc_suspend, smfc_resume)
	SET_RUNTIME_PM_OPS(smfc_runtime_suspend, smfc_runtime_resume, NULL)
};

static struct platform_driver exynos_smfc_driver = {
	.probe		= exynos_smfc_probe,
	.remove		= exynos_smfc_remove,
	.driver = {
		.name		= MODULE_NAME,
		.of_match_table	= of_match_ptr(exynos_smfc_match),
		.pm		= &exynos_smfc_pm_ops,
	},
};
module_platform_driver(exynos_smfc_driver);

MODULE_AUTHOR("Cho KyongHo <pullip.cho@samsung.com>");
MODULE_DESCRIPTION("Exynos Still MFC (SMFC) Hardware JPEG V4L2 Driver");
MODULE_LICENSE("GPL");
