// SPDX-License-Identifier: GPL-2.0-only
/*
 * In-kernel Linux IIO bridge for the Broadcom BCM4773 / BCM47752 Samsung SSP
 * SensorHub running behind a BBD host daemon (/dev/bbd_sensor + RPC 0x21).
 *
 * Registers IIO devices dynamically once ESW:READY is reported and the host
 * daemon has /dev/bbd_sensor open, and unregisters them cleanly on ESW down,
 * daemon exit, or driver removal. Sensors are enabled on demand with an idle
 * auto-disable timeout so the hub does not stream continuously when unused.
 */

#include <linux/atomic.h>
#include <linux/backlight.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/errno.h>
#include <linux/iio/iio.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/unaligned.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#include <drm/exynos9820_decon.h>

#include "ssp_bcm477x_iio.h"

/* Samsung SSP wire protocol constants (Stock: ssp_bbd.c / ssp_i2c.c) */
#define SSP_AP2HUB_READ				0
#define SSP_AP2HUB_WRITE			1
#define SSP_HUB2AP_WRITE			2

#define SSP_MSG_WHOAMI				0x0f
#define SSP_MSG_FIRMWARE_REV			0xf0
#define SSP_MSG_SENSOR_SCANNING			0xf4
#define SSP_MSG_STATUS_WAKEUP			0xd1
#define SSP_MSG_STATUS_RESUME			0xd3
#define SSP_MSG_PANEL_INFORMATION		0x91
#define SSP_MSG_BYPASS_SENSOR_ADD		0xa1
#define SSP_MSG_BYPASS_SENSOR_RM		0xa2

#define SSP_PANEL_DEFAULT_AOR_RATIO		255

#define SSP_INST_DEBUG_DATA			0x03
#define SSP_INST_BYPASS_DATA			0x37

#define SSP_SENSOR_ACCEL			0
#define SSP_SENSOR_GYRO				1
#define SSP_SENSOR_MAGN				4
#define SSP_SENSOR_PRESS			5
#define SSP_SENSOR_PROX				7
#define SSP_SENSOR_LIGHT			9

#define SSP_DEFAULT_DELAY_MS			50
#define SSP_CMD_TIMEOUT_MS			1500
#define SSP_SAMPLE_TIMEOUT_MS			1500
#define SSP_IDLE_DISABLE_MS			5000
#define SSP_RX_STREAM_CAP			4096
#define SSP_PROX_NEAR_LEVEL			128

enum bcm477x_iio_slot {
	SLOT_ACCEL = 0,
	SLOT_GYRO,
	SLOT_MAGN,
	SLOT_PRESS,
	SLOT_PROX,
	SLOT_LIGHT,
	SLOT_COUNT,
};

struct ssp_msg_hdr {
	u8 cmd;
	__le16 length;
	__le16 options;
	__le32 data;
} __packed;

struct ssp_add_sensor_payload {
	u8 type;
	__le32 delay_ms;
	__le32 batch_latency_ms;
	u8 batch_opt;
} __packed;

struct ssp_rm_sensor_payload {
	u8 type;
	__le32 delay_ms;
} __packed;

struct ssp_panel_info_payload {
	__le32 brightness;
	__le32 aor_ratio;
} __packed;

struct bcm477x_iio_sensor_state {
	struct bcm477x_ssp_iio *parent;
	struct iio_dev *indio_dev;
	struct delayed_work idle_work;
	wait_queue_head_t wait;
	u8 ssp_type;
	bool supported;
	bool enabled;
	bool has_sample;
	u32 seq;
	u32 delay_ms;

	/* Latest decoded sample values */
	s32 val[6];
};

struct bcm477x_ssp_iio {
	struct device *dev;
	bcm477x_ssp_send_fn send_fn;
	void *send_ctx;

	struct workqueue_struct *wq;
	struct work_struct init_work;
	struct work_struct down_work;
	struct work_struct panel_work;
	struct notifier_block panel_nb;
	atomic_t panel_pending_brightness;
	int panel_sent_brightness;

	struct mutex reg_lock;	/* protects registration lifecycle */
	struct mutex cmd_lock;	/* serializes in-flight SSP commands */

	spinlock_t lock;	/* protects rx_stream, cmd buffers, samples */
	u8 rx_stream[SSP_RX_STREAM_CAP];
	size_t rx_len;

	struct completion cmd_done;
	u8 pending_write_buf[32];
	size_t pending_write_len;
	u8 pending_read_buf[16];
	size_t pending_read_want;
	bool read_ok;

	bool esw_up;
	bool init_done;
	bool registered;
	bool destroying;

	u8 whoami;
	u32 fw_rev;
	u64 scanning_mask;

	struct iio_mount_matrix accel_orientation;
	struct bcm477x_iio_sensor_state sensors[SLOT_COUNT];
};

struct bcm477x_iio_chan_priv {
	struct bcm477x_ssp_iio *iio;
	enum bcm477x_iio_slot slot;
};

static int bcm477x_iio_slot_to_ssp(enum bcm477x_iio_slot slot)
{
	switch (slot) {
	case SLOT_ACCEL:
		return SSP_SENSOR_ACCEL;
	case SLOT_GYRO:
		return SSP_SENSOR_GYRO;
	case SLOT_MAGN:
		return SSP_SENSOR_MAGN;
	case SLOT_PRESS:
		return SSP_SENSOR_PRESS;
	case SLOT_PROX:
		return SSP_SENSOR_PROX;
	case SLOT_LIGHT:
		return SSP_SENSOR_LIGHT;
	default:
		return -EINVAL;
	}
}

static int bcm477x_iio_ssp_to_slot(u8 ssp_type)
{
	switch (ssp_type) {
	case SSP_SENSOR_ACCEL:
		return SLOT_ACCEL;
	case SSP_SENSOR_GYRO:
		return SLOT_GYRO;
	case SSP_SENSOR_MAGN:
		return SLOT_MAGN;
	case SSP_SENSOR_PRESS:
		return SLOT_PRESS;
	case SSP_SENSOR_PROX:
		return SLOT_PROX;
	case SSP_SENSOR_LIGHT:
		return SLOT_LIGHT;
	default:
		return -EINVAL;
	}
}

static int bcm477x_ssp_read_cmd(struct bcm477x_ssp_iio *iio, u8 cmd,
				u8 *out, size_t len)
{
	struct ssp_msg_hdr hdr = {
		.cmd = cmd,
		.length = cpu_to_le16(len),
		.options = cpu_to_le16(SSP_AP2HUB_READ),
		.data = 0,
	};
	unsigned long flags, rem;
	int ret;

	if (!len || len > sizeof(iio->pending_read_buf))
		return -EINVAL;

	mutex_lock(&iio->cmd_lock);
	if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying)) {
		mutex_unlock(&iio->cmd_lock);
		return -ENODEV;
	}

	spin_lock_irqsave(&iio->lock, flags);
	iio->pending_read_want = len;
	iio->read_ok = false;
	reinit_completion(&iio->cmd_done);
	spin_unlock_irqrestore(&iio->lock, flags);

	ret = iio->send_fn(iio->send_ctx, (const u8 *)&hdr, sizeof(hdr));
	if (ret < 0)
		goto out_clear;

	rem = wait_for_completion_timeout(&iio->cmd_done,
					  msecs_to_jiffies(SSP_CMD_TIMEOUT_MS));
	if (!rem) {
		ret = -ETIMEDOUT;
		goto out_clear;
	}

	spin_lock_irqsave(&iio->lock, flags);
	if (iio->read_ok) {
		memcpy(out, iio->pending_read_buf, len);
		ret = 0;
	} else {
		ret = -EIO;
	}
	iio->pending_read_want = 0;
	spin_unlock_irqrestore(&iio->lock, flags);

	mutex_unlock(&iio->cmd_lock);
	return ret;

out_clear:
	spin_lock_irqsave(&iio->lock, flags);
	iio->pending_read_want = 0;
	spin_unlock_irqrestore(&iio->lock, flags);
	mutex_unlock(&iio->cmd_lock);
	return ret;
}

static int bcm477x_ssp_write_cmd(struct bcm477x_ssp_iio *iio, u8 cmd,
				 const u8 *payload, size_t len)
{
	struct ssp_msg_hdr hdr = {
		.cmd = cmd,
		.length = cpu_to_le16(len),
		.options = cpu_to_le16(SSP_AP2HUB_WRITE),
		.data = 0,
	};
	unsigned long flags, rem;
	int ret;

	if (len > sizeof(iio->pending_write_buf))
		return -EINVAL;

	mutex_lock(&iio->cmd_lock);
	if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying)) {
		mutex_unlock(&iio->cmd_lock);
		return -ENODEV;
	}

	if (!len) {
		ret = iio->send_fn(iio->send_ctx, (const u8 *)&hdr, sizeof(hdr));
		mutex_unlock(&iio->cmd_lock);
		return ret;
	}

	spin_lock_irqsave(&iio->lock, flags);
	memcpy(iio->pending_write_buf, payload, len);
	iio->pending_write_len = len;
	reinit_completion(&iio->cmd_done);
	spin_unlock_irqrestore(&iio->lock, flags);

	ret = iio->send_fn(iio->send_ctx, (const u8 *)&hdr, sizeof(hdr));
	if (ret < 0)
		goto out_clear;

	rem = wait_for_completion_timeout(&iio->cmd_done,
					  msecs_to_jiffies(SSP_CMD_TIMEOUT_MS));
	if (!rem) {
		ret = -ETIMEDOUT;
		goto out_clear;
	}

	ret = READ_ONCE(iio->esw_up) ? 0 : -ENODEV;

out_clear:
	spin_lock_irqsave(&iio->lock, flags);
	iio->pending_write_len = 0;
	spin_unlock_irqrestore(&iio->lock, flags);
	mutex_unlock(&iio->cmd_lock);
	return ret;
}

static int bcm477x_iio_enable_sensor(struct bcm477x_ssp_iio *iio,
				     struct bcm477x_iio_sensor_state *st)
{
	struct ssp_add_sensor_payload pl = {
		.type = st->ssp_type,
		.delay_ms = cpu_to_le32(st->delay_ms),
		.batch_latency_ms = 0,
		.batch_opt = 0,
	};
	int ret;

	ret = bcm477x_ssp_write_cmd(iio, SSP_MSG_BYPASS_SENSOR_ADD,
				    (const u8 *)&pl, sizeof(pl));
	if (!ret) {
		unsigned long flags;

		spin_lock_irqsave(&iio->lock, flags);
		st->enabled = true;
		st->has_sample = false;
		spin_unlock_irqrestore(&iio->lock, flags);
	}
	return ret;
}

static void bcm477x_iio_disable_sensor(struct bcm477x_ssp_iio *iio,
				       struct bcm477x_iio_sensor_state *st)
{
	struct ssp_rm_sensor_payload pl = {
		.type = st->ssp_type,
		.delay_ms = cpu_to_le32(st->delay_ms),
	};
	unsigned long flags;
	bool was_enabled;

	spin_lock_irqsave(&iio->lock, flags);
	was_enabled = st->enabled;
	st->enabled = false;
	st->has_sample = false;
	spin_unlock_irqrestore(&iio->lock, flags);

	if (was_enabled && READ_ONCE(iio->esw_up))
		bcm477x_ssp_write_cmd(iio, SSP_MSG_BYPASS_SENSOR_RM,
				      (const u8 *)&pl, sizeof(pl));
}

static void bcm477x_iio_idle_work_fn(struct work_struct *work)
{
	struct bcm477x_iio_sensor_state *st =
		container_of(work, struct bcm477x_iio_sensor_state,
			     idle_work.work);

	bcm477x_iio_disable_sensor(st->parent, st);
}

static void bcm477x_iio_decode_bypass(struct bcm477x_ssp_iio *iio,
				      const u8 *data, size_t len)
{
	size_t idx = 1;

	if (!len || data[0] != SSP_INST_BYPASS_DATA)
		return;

	while (idx < len) {
		u8 stype = data[idx++];
		int slot;

		if (stype == SSP_INST_BYPASS_DATA)
			continue;

		if (stype == SSP_INST_DEBUG_DATA) {
			u16 dlen;

			if (idx + 2 > len)
				break;
			dlen = get_unaligned_le16(&data[idx]);
			idx += 2;
			if (idx + dlen > len)
				break;
			idx += dlen;
			continue;
		}

		slot = bcm477x_iio_ssp_to_slot(stype);
		if (slot < 0)
			break;

		switch (stype) {
		case SSP_SENSOR_ACCEL: {
			struct bcm477x_iio_sensor_state *st = &iio->sensors[SLOT_ACCEL];

			if (idx + 14 > len)
				return;
			st->val[0] = (s16)get_unaligned_le16(&data[idx]);
			st->val[1] = (s16)get_unaligned_le16(&data[idx + 2]);
			st->val[2] = (s16)get_unaligned_le16(&data[idx + 4]);
			st->has_sample = true;
			st->seq++;
			wake_up_interruptible(&st->wait);
			idx += 14;
			break;
		}
		case SSP_SENSOR_GYRO: {
			struct bcm477x_iio_sensor_state *st = &iio->sensors[SLOT_GYRO];

			if (idx + 20 > len)
				return;
			st->val[0] = (s32)get_unaligned_le32(&data[idx]);
			st->val[1] = (s32)get_unaligned_le32(&data[idx + 4]);
			st->val[2] = (s32)get_unaligned_le32(&data[idx + 8]);
			st->has_sample = true;
			st->seq++;
			wake_up_interruptible(&st->wait);
			idx += 20;
			break;
		}
		case SSP_SENSOR_MAGN: {
			struct bcm477x_iio_sensor_state *st = &iio->sensors[SLOT_MAGN];

			if (idx + 16 > len)
				return;
			st->val[0] = (s16)get_unaligned_le16(&data[idx]);
			st->val[1] = (s16)get_unaligned_le16(&data[idx + 2]);
			st->val[2] = (s16)get_unaligned_le16(&data[idx + 4]);
			st->has_sample = true;
			st->seq++;
			wake_up_interruptible(&st->wait);
			idx += 16;
			break;
		}
		case SSP_SENSOR_PRESS: {
			struct bcm477x_iio_sensor_state *st = &iio->sensors[SLOT_PRESS];

			if (idx + 14 > len)
				return;
			st->val[0] = (s32)get_unaligned_le32(&data[idx]);
			st->val[1] = (s16)get_unaligned_le16(&data[idx + 4]);
			st->has_sample = true;
			st->seq++;
			wake_up_interruptible(&st->wait);
			idx += 14;
			break;
		}
		case SSP_SENSOR_PROX: {
			struct bcm477x_iio_sensor_state *st = &iio->sensors[SLOT_PROX];
			u8 prox_far;

			if (idx + 15 > len)
				return;
			prox_far = data[idx];
			/*
			 * BCM47752 reports 255 for FAR and 0 for NEAR; invert
			 * to standard IIO proximity convention (0=far, 255=near)
			 * matching nearlevel=128.
			 */
			st->val[0] = 255 - prox_far;
			st->val[1] = get_unaligned_le16(&data[idx + 1]);
			st->has_sample = true;
			st->seq++;
			wake_up_interruptible(&st->wait);
			idx += 15;
			break;
		}
		case SSP_SENSOR_LIGHT: {
			struct bcm477x_iio_sensor_state *st = &iio->sensors[SLOT_LIGHT];

			if (idx + 29 > len)
				return;
			st->val[0] = (s32)get_unaligned_le32(&data[idx]);	/* lux */
			st->val[1] = get_unaligned_le16(&data[idx + 8]);	/* r */
			st->val[2] = get_unaligned_le16(&data[idx + 10]);	/* g */
			st->val[3] = get_unaligned_le16(&data[idx + 12]);	/* b */
			st->val[4] = get_unaligned_le16(&data[idx + 14]);	/* c */
			st->has_sample = true;
			st->seq++;
			wake_up_interruptible(&st->wait);
			idx += 29;
			break;
		}
		default:
			return;
		}
	}
}

void bcm477x_iio_on_rpc_response(struct bcm477x_ssp_iio *iio,
				 const u8 *body, size_t len)
{
	u8 write_copy[32];
	size_t write_len = 0;
	unsigned long flags;
	u16 inner_len;
	size_t avail;

	if (!iio || len < 2)
		return;

	inner_len = get_unaligned_le16(body);
	avail = min_t(size_t, inner_len, len - 2);
	if (!avail)
		return;

	spin_lock_irqsave(&iio->lock, flags);
	if (iio->rx_len + avail > sizeof(iio->rx_stream)) {
		iio->rx_len = 0;
		if (avail > sizeof(iio->rx_stream)) {
			spin_unlock_irqrestore(&iio->lock, flags);
			return;
		}
	}
	memcpy(iio->rx_stream + iio->rx_len, body + 2, avail);
	iio->rx_len += avail;

	while (iio->rx_len >= 4) {
		u16 opts = get_unaligned_le16(iio->rx_stream);
		u16 mlen = get_unaligned_le16(iio->rx_stream + 2);
		u8 mtype = opts & 0x3;

		if (mtype == SSP_AP2HUB_WRITE) {
			memmove(iio->rx_stream, iio->rx_stream + 4,
				iio->rx_len - 4);
			iio->rx_len -= 4;

			if (iio->pending_write_len &&
			    iio->pending_write_len == mlen &&
			    mlen <= sizeof(write_copy)) {
				memcpy(write_copy, iio->pending_write_buf, mlen);
				write_len = mlen;
				iio->pending_write_len = 0;
			}
			continue;
		}

		if (mtype == SSP_AP2HUB_READ) {
			if (iio->rx_len < (size_t)4 + mlen)
				break;

			if (iio->pending_read_want == mlen &&
			    mlen <= sizeof(iio->pending_read_buf)) {
				memcpy(iio->pending_read_buf,
				       iio->rx_stream + 4, mlen);
				iio->read_ok = true;
				complete(&iio->cmd_done);
			}
			memmove(iio->rx_stream, iio->rx_stream + 4 + mlen,
				iio->rx_len - (4 + mlen));
			iio->rx_len -= 4 + mlen;
			continue;
		}

		if (mtype == SSP_HUB2AP_WRITE) {
			if (iio->rx_len < (size_t)4 + mlen)
				break;

			if (mlen > 0 && iio->rx_stream[4] == SSP_INST_BYPASS_DATA)
				bcm477x_iio_decode_bypass(iio,
							  iio->rx_stream + 4,
							  mlen);

			memmove(iio->rx_stream, iio->rx_stream + 4 + mlen,
				iio->rx_len - (4 + mlen));
			iio->rx_len -= 4 + mlen;
			continue;
		}

		/* Unknown framing type: resync stream */
		iio->rx_len = 0;
		break;
	}
	spin_unlock_irqrestore(&iio->lock, flags);

	if (write_len) {
		iio->send_fn(iio->send_ctx, write_copy, write_len);
		complete(&iio->cmd_done);
	}
}

static int bcm477x_iio_ensure_sample(struct bcm477x_ssp_iio *iio,
				     struct bcm477x_iio_sensor_state *st,
				     int idx, int *val)
{
	unsigned long flags;
	bool need_enable, has_sample;
	u32 seq_before;
	int ret;

	if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying))
		return -ENODEV;

	spin_lock_irqsave(&iio->lock, flags);
	need_enable = !st->enabled;
	has_sample = st->has_sample;
	seq_before = st->seq;
	if (!need_enable && has_sample)
		*val = st->val[idx];
	spin_unlock_irqrestore(&iio->lock, flags);

	if (need_enable) {
		ret = bcm477x_iio_enable_sensor(iio, st);
		if (ret)
			return ret;
	}

	if (need_enable || !has_sample) {
		long wret = wait_event_interruptible_timeout(
			st->wait,
			!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying) ||
			(st->has_sample && st->seq != seq_before),
			msecs_to_jiffies(SSP_SAMPLE_TIMEOUT_MS));

		if (wret < 0)
			return wret;
		if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying))
			return -ENODEV;
		if (!wret && !st->has_sample)
			return -ETIMEDOUT;

		spin_lock_irqsave(&iio->lock, flags);
		*val = st->val[idx];
		spin_unlock_irqrestore(&iio->lock, flags);
	}

	mod_delayed_work(system_dfl_wq, &st->idle_work,
			 msecs_to_jiffies(SSP_IDLE_DISABLE_MS));
	return 0;
}

static int bcm477x_iio_read_raw(struct iio_dev *indio_dev,
				struct iio_chan_spec const *chan,
				int *val, int *val2, long mask)
{
	struct bcm477x_iio_chan_priv *priv = iio_priv(indio_dev);
	struct bcm477x_ssp_iio *iio = priv->iio;
	struct bcm477x_iio_sensor_state *st = &iio->sensors[priv->slot];
	int raw, ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		if (chan->address >= ARRAY_SIZE(st->val))
			return -EINVAL;
		ret = bcm477x_iio_ensure_sample(iio, st, chan->address, &raw);
		if (ret)
			return ret;
		*val = raw;
		return IIO_VAL_INT;

	case IIO_CHAN_INFO_PROCESSED:
		if (chan->address >= ARRAY_SIZE(st->val))
			return -EINVAL;
		ret = bcm477x_iio_ensure_sample(iio, st, chan->address, &raw);
		if (ret)
			return ret;
		if (priv->slot == SLOT_PRESS && chan->type == IIO_PRESSURE) {
			/* 4096 LSB/hPa = 40960 LSB/kPa */
			*val = raw;
			*val2 = 40960;
			return IIO_VAL_FRACTIONAL;
		}
		if (priv->slot == SLOT_PRESS && chan->type == IIO_TEMP) {
			/* 100 LSB/degC -> millidegrees C */
			*val = raw * 10;
			return IIO_VAL_INT;
		}
		/* SLOT_LIGHT IIO_LIGHT: direct lux */
		*val = raw;
		return IIO_VAL_INT;

	case IIO_CHAN_INFO_SCALE:
		switch (priv->slot) {
		case SLOT_ACCEL:
			/* 9.80665 / 4096 = 0.002394202 m/s^2 per LSB */
			*val = 0;
			*val2 = 2394202;
			return IIO_VAL_INT_PLUS_NANO;
		case SLOT_GYRO:
			/* 0.001 deg/s = 17453e-9 rad/s */
			*val = 0;
			*val2 = 17453;
			return IIO_VAL_INT_PLUS_NANO;
		case SLOT_MAGN:
			/* ~0.015 uT/LSB = 0.00015 Gauss/LSB */
			*val = 0;
			*val2 = 150000;
			return IIO_VAL_INT_PLUS_NANO;
		default:
			return -EINVAL;
		}

	case IIO_CHAN_INFO_SAMP_FREQ:
		*val = 1000 / st->delay_ms;
		*val2 = (1000 % st->delay_ms) * 1000;
		return IIO_VAL_INT_PLUS_MICRO;

	default:
		return -EINVAL;
	}
}

static const struct iio_info bcm477x_iio_info = {
	.read_raw = bcm477x_iio_read_raw,
};

static const struct iio_mount_matrix *
bcm477x_get_mount_matrix(const struct iio_dev *indio_dev,
			 const struct iio_chan_spec *chan)
{
	struct bcm477x_iio_chan_priv *priv = iio_priv(indio_dev);

	return &priv->iio->accel_orientation;
}

static const struct iio_chan_spec_ext_info bcm477x_accel_ext_info[] = {
	IIO_MOUNT_MATRIX(IIO_SHARED_BY_DIR, bcm477x_get_mount_matrix),
	{ }
};

static ssize_t bcm477x_prox_read_nearlevel(struct iio_dev *indio_dev,
					   uintptr_t priv,
					   const struct iio_chan_spec *chan,
					   char *buf)
{
	return sysfs_emit(buf, "%u\n", SSP_PROX_NEAR_LEVEL);
}

static const struct iio_chan_spec_ext_info bcm477x_prox_ext_info[] = {
	{
		.name = "nearlevel",
		.shared = IIO_SEPARATE,
		.read = bcm477x_prox_read_nearlevel,
	},
	{ }
};

#define SSP_3D_CHAN(_type, _mod, _addr, _ext) {				\
	.type = _type,							\
	.modified = 1,							\
	.channel2 = _mod,						\
	.address = _addr,						\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),			\
	.info_mask_shared_by_type = BIT(IIO_CHAN_INFO_SCALE) |		\
				    BIT(IIO_CHAN_INFO_SAMP_FREQ),	\
	.ext_info = _ext,						\
}

static const struct iio_chan_spec bcm477x_accel_chans[] = {
	SSP_3D_CHAN(IIO_ACCEL, IIO_MOD_X, 0, bcm477x_accel_ext_info),
	SSP_3D_CHAN(IIO_ACCEL, IIO_MOD_Y, 1, bcm477x_accel_ext_info),
	SSP_3D_CHAN(IIO_ACCEL, IIO_MOD_Z, 2, bcm477x_accel_ext_info),
};

static const struct iio_chan_spec bcm477x_gyro_chans[] = {
	SSP_3D_CHAN(IIO_ANGL_VEL, IIO_MOD_X, 0, NULL),
	SSP_3D_CHAN(IIO_ANGL_VEL, IIO_MOD_Y, 1, NULL),
	SSP_3D_CHAN(IIO_ANGL_VEL, IIO_MOD_Z, 2, NULL),
};

static const struct iio_chan_spec bcm477x_magn_chans[] = {
	SSP_3D_CHAN(IIO_MAGN, IIO_MOD_X, 0, NULL),
	SSP_3D_CHAN(IIO_MAGN, IIO_MOD_Y, 1, NULL),
	SSP_3D_CHAN(IIO_MAGN, IIO_MOD_Z, 2, NULL),
};

static const struct iio_chan_spec bcm477x_press_chans[] = {
	{
		.type = IIO_PRESSURE,
		.address = 0,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
	{
		.type = IIO_TEMP,
		.address = 1,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
};

static const struct iio_chan_spec bcm477x_prox_chans[] = {
	{
		.type = IIO_PROXIMITY,
		.address = 0,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),
		.ext_info = bcm477x_prox_ext_info,
	},
};

static const struct iio_chan_spec bcm477x_light_chans[] = {
	{
		.type = IIO_LIGHT,
		.address = 0,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
	{
		.type = IIO_INTENSITY,
		.modified = 1,
		.channel2 = IIO_MOD_LIGHT_RED,
		.address = 1,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),
	},
	{
		.type = IIO_INTENSITY,
		.modified = 1,
		.channel2 = IIO_MOD_LIGHT_GREEN,
		.address = 2,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),
	},
	{
		.type = IIO_INTENSITY,
		.modified = 1,
		.channel2 = IIO_MOD_LIGHT_BLUE,
		.address = 3,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),
	},
	{
		.type = IIO_INTENSITY,
		.modified = 1,
		.channel2 = IIO_MOD_LIGHT_CLEAR,
		.address = 4,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),
	},
};

struct bcm477x_iio_desc {
	const char *name;
	const struct iio_chan_spec *chans;
	int num_chans;
};

static const struct bcm477x_iio_desc bcm477x_iio_descs[SLOT_COUNT] = {
	[SLOT_ACCEL] = {
		.name = "ssp-bcm477x-accel",
		.chans = bcm477x_accel_chans,
		.num_chans = ARRAY_SIZE(bcm477x_accel_chans),
	},
	[SLOT_GYRO] = {
		.name = "ssp-bcm477x-gyro",
		.chans = bcm477x_gyro_chans,
		.num_chans = ARRAY_SIZE(bcm477x_gyro_chans),
	},
	[SLOT_MAGN] = {
		.name = "ssp-bcm477x-magn",
		.chans = bcm477x_magn_chans,
		.num_chans = ARRAY_SIZE(bcm477x_magn_chans),
	},
	[SLOT_PRESS] = {
		.name = "ssp-bcm477x-press",
		.chans = bcm477x_press_chans,
		.num_chans = ARRAY_SIZE(bcm477x_press_chans),
	},
	[SLOT_PROX] = {
		.name = "ssp-bcm477x-prox",
		.chans = bcm477x_prox_chans,
		.num_chans = ARRAY_SIZE(bcm477x_prox_chans),
	},
	[SLOT_LIGHT] = {
		.name = "ssp-bcm477x-als",
		.chans = bcm477x_light_chans,
		.num_chans = ARRAY_SIZE(bcm477x_light_chans),
	},
};

static void bcm477x_iio_unregister_all(struct bcm477x_ssp_iio *iio)
{
	int i;

	mutex_lock(&iio->reg_lock);
	for (i = 0; i < SLOT_COUNT; i++) {
		struct bcm477x_iio_sensor_state *st = &iio->sensors[i];

		cancel_delayed_work_sync(&st->idle_work);
		if (st->indio_dev) {
			iio_device_unregister(st->indio_dev);
			iio_device_free(st->indio_dev);
			st->indio_dev = NULL;
		}
		st->enabled = false;
		st->has_sample = false;
		st->supported = false;
	}
	iio->registered = false;
	mutex_unlock(&iio->reg_lock);
}

static int bcm477x_iio_read_raw_backlight(void)
{
#if IS_REACHABLE(CONFIG_BACKLIGHT_CLASS_DEVICE)
	struct backlight_device *bd = backlight_device_get_by_type(BACKLIGHT_RAW);

	if (bd)
		return clamp(backlight_get_brightness(bd), 0, 255);
#endif
	return -ENODEV;
}

static int bcm477x_iio_send_panel_info(struct bcm477x_ssp_iio *iio,
				       int brightness)
{
	struct ssp_panel_info_payload pl = {
		.brightness = cpu_to_le32(clamp(brightness, 0, 255)),
		.aor_ratio = cpu_to_le32(SSP_PANEL_DEFAULT_AOR_RATIO),
	};

	static_assert(sizeof(pl) == 8);
	return bcm477x_ssp_write_cmd(iio, SSP_MSG_PANEL_INFORMATION,
				     (const u8 *)&pl, sizeof(pl));
}

static void bcm477x_iio_panel_work_fn(struct work_struct *work)
{
	struct bcm477x_ssp_iio *iio =
		container_of(work, struct bcm477x_ssp_iio, panel_work);
	int brightness, ret;

	if (!READ_ONCE(iio->init_done) || !READ_ONCE(iio->esw_up) ||
	    READ_ONCE(iio->destroying))
		return;

	brightness = atomic_read(&iio->panel_pending_brightness);
	if (brightness < 0 || brightness == iio->panel_sent_brightness)
		return;

	ret = bcm477x_iio_send_panel_info(iio, brightness);
	if (!ret)
		iio->panel_sent_brightness = brightness;
	else
		dev_dbg(iio->dev,
			"SSP PANEL_INFORMATION (%d) failed: %d\n",
			brightness, ret);
}

static int bcm477x_iio_panel_notify(struct notifier_block *nb,
				    unsigned long val, void *data)
{
	struct bcm477x_ssp_iio *iio =
		container_of(nb, struct bcm477x_ssp_iio, panel_nb);
	int brightness = clamp_t(int, val, 0, 255);

	if (READ_ONCE(iio->destroying))
		return NOTIFY_DONE;

	atomic_set(&iio->panel_pending_brightness, brightness);
	if (READ_ONCE(iio->init_done) && READ_ONCE(iio->esw_up))
		queue_work(iio->wq, &iio->panel_work);

	return NOTIFY_OK;
}

static void bcm477x_iio_init_work_fn(struct work_struct *work)
{
	struct bcm477x_ssp_iio *iio =
		container_of(work, struct bcm477x_ssp_iio, init_work);
	__le32 fw_le;
	__le64 scan_le;
	u8 whoami = 0;
	int i, init_bl, ret;

	/* Allow lhd to finish ESW:READY startup before queuing RPC 0x20 */
	msleep(350);
	if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying))
		return;

	ret = bcm477x_ssp_read_cmd(iio, SSP_MSG_WHOAMI, &whoami, sizeof(whoami));
	if (ret) {
		dev_warn(iio->dev, "SSP WHOAMI failed: %d\n", ret);
		return;
	}
	ret = bcm477x_ssp_read_cmd(iio, SSP_MSG_FIRMWARE_REV,
				   (u8 *)&fw_le, sizeof(fw_le));
	if (ret) {
		dev_warn(iio->dev, "SSP FIRMWARE_REV failed: %d\n", ret);
		return;
	}
	ret = bcm477x_ssp_read_cmd(iio, SSP_MSG_SENSOR_SCANNING,
				   (u8 *)&scan_le, sizeof(scan_le));
	if (ret) {
		dev_warn(iio->dev, "SSP SENSOR_SCANNING failed: %d\n", ret);
		return;
	}

	iio->whoami = whoami;
	iio->fw_rev = le32_to_cpu(fw_le);
	iio->scanning_mask = le64_to_cpu(scan_le);

	bcm477x_ssp_write_cmd(iio, SSP_MSG_STATUS_WAKEUP, NULL, 0);
	bcm477x_ssp_write_cmd(iio, SSP_MSG_STATUS_RESUME, NULL, 0);

	if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying))
		return;

	mutex_lock(&iio->reg_lock);
	if (iio->registered || !READ_ONCE(iio->esw_up) ||
	    READ_ONCE(iio->destroying)) {
		mutex_unlock(&iio->reg_lock);
		return;
	}

	for (i = 0; i < SLOT_COUNT; i++) {
		struct bcm477x_iio_sensor_state *st = &iio->sensors[i];
		const struct bcm477x_iio_desc *desc = &bcm477x_iio_descs[i];
		struct bcm477x_iio_chan_priv *priv;
		struct iio_dev *indio_dev;

		if (!(iio->scanning_mask & BIT_ULL(st->ssp_type)))
			continue;

		indio_dev = iio_device_alloc(iio->dev, sizeof(*priv));
		if (!indio_dev)
			continue;

		priv = iio_priv(indio_dev);
		priv->iio = iio;
		priv->slot = i;

		indio_dev->name = desc->name;
		indio_dev->info = &bcm477x_iio_info;
		indio_dev->modes = INDIO_DIRECT_MODE;
		indio_dev->channels = desc->chans;
		indio_dev->num_channels = desc->num_chans;

		ret = iio_device_register(indio_dev);
		if (ret) {
			dev_warn(iio->dev, "failed to register IIO %s: %d\n",
				 desc->name, ret);
			iio_device_free(indio_dev);
			continue;
		}
		st->indio_dev = indio_dev;
		st->supported = true;
	}
	iio->registered = true;
	mutex_unlock(&iio->reg_lock);

	dev_info(iio->dev,
		 "SSP IIO bridge ready (whoami=0x%02x fw=%u scanning=0x%016llx)\n",
		 iio->whoami, iio->fw_rev, iio->scanning_mask);

	if (!READ_ONCE(iio->esw_up) || READ_ONCE(iio->destroying))
		return;

	iio->panel_sent_brightness = -1;
	init_bl = bcm477x_iio_read_raw_backlight();
	if (init_bl >= 0)
		atomic_cmpxchg(&iio->panel_pending_brightness, -1, init_bl);
	WRITE_ONCE(iio->init_done, true);
	if (atomic_read(&iio->panel_pending_brightness) >= 0)
		queue_work(iio->wq, &iio->panel_work);
}

static void bcm477x_iio_down_work_fn(struct work_struct *work)
{
	struct bcm477x_ssp_iio *iio =
		container_of(work, struct bcm477x_ssp_iio, down_work);

	cancel_work_sync(&iio->init_work);
	bcm477x_iio_unregister_all(iio);
}

void bcm477x_iio_on_esw_ready(struct bcm477x_ssp_iio *iio)
{
	unsigned long flags;

	if (!iio || READ_ONCE(iio->destroying))
		return;

	spin_lock_irqsave(&iio->lock, flags);
	iio->rx_len = 0;
	iio->pending_write_len = 0;
	iio->pending_read_want = 0;
	spin_unlock_irqrestore(&iio->lock, flags);

	WRITE_ONCE(iio->init_done, false);
	WRITE_ONCE(iio->esw_up, true);
	queue_work(iio->wq, &iio->init_work);
}

void bcm477x_iio_on_esw_down(struct bcm477x_ssp_iio *iio)
{
	int i;

	if (!iio)
		return;

	WRITE_ONCE(iio->init_done, false);
	WRITE_ONCE(iio->esw_up, false);
	complete_all(&iio->cmd_done);
	for (i = 0; i < SLOT_COUNT; i++)
		wake_up_interruptible_all(&iio->sensors[i].wait);

	if (!READ_ONCE(iio->destroying))
		queue_work(iio->wq, &iio->down_work);
}

struct bcm477x_ssp_iio *bcm477x_iio_create(struct device *dev,
					   bcm477x_ssp_send_fn send_fn,
					   void *ctx)
{
	struct bcm477x_ssp_iio *iio;
	int i, ret;

	iio = kzalloc(sizeof(*iio), GFP_KERNEL);
	if (!iio)
		return ERR_PTR(-ENOMEM);

	iio->dev = dev;
	iio->send_fn = send_fn;
	iio->send_ctx = ctx;

	mutex_init(&iio->reg_lock);
	mutex_init(&iio->cmd_lock);
	spin_lock_init(&iio->lock);
	init_completion(&iio->cmd_done);

	ret = iio_read_mount_matrix(dev, &iio->accel_orientation);
	if (ret) {
		kfree(iio);
		return ERR_PTR(ret);
	}

	iio->wq = alloc_ordered_workqueue("bcm477x-iio", 0);
	if (!iio->wq) {
		kfree(iio);
		return ERR_PTR(-ENOMEM);
	}

	INIT_WORK(&iio->init_work, bcm477x_iio_init_work_fn);
	INIT_WORK(&iio->down_work, bcm477x_iio_down_work_fn);
	INIT_WORK(&iio->panel_work, bcm477x_iio_panel_work_fn);
	atomic_set(&iio->panel_pending_brightness, -1);
	iio->panel_sent_brightness = -1;
	iio->panel_nb.notifier_call = bcm477x_iio_panel_notify;

	for (i = 0; i < SLOT_COUNT; i++) {
		struct bcm477x_iio_sensor_state *st = &iio->sensors[i];

		st->parent = iio;
		st->ssp_type = bcm477x_iio_slot_to_ssp(i);
		st->delay_ms = SSP_DEFAULT_DELAY_MS;
		init_waitqueue_head(&st->wait);
		INIT_DELAYED_WORK(&st->idle_work, bcm477x_iio_idle_work_fn);
	}

	s10_panel_backlight_register_notifier(&iio->panel_nb);

	return iio;
}

void bcm477x_iio_destroy(struct bcm477x_ssp_iio *iio)
{
	int i;

	if (!iio)
		return;

	WRITE_ONCE(iio->destroying, true);
	WRITE_ONCE(iio->init_done, false);
	WRITE_ONCE(iio->esw_up, false);
	s10_panel_backlight_unregister_notifier(&iio->panel_nb);
	complete_all(&iio->cmd_done);
	for (i = 0; i < SLOT_COUNT; i++)
		wake_up_interruptible_all(&iio->sensors[i].wait);

	cancel_work_sync(&iio->init_work);
	cancel_work_sync(&iio->down_work);
	cancel_work_sync(&iio->panel_work);
	bcm477x_iio_unregister_all(iio);
	destroy_workqueue(iio->wq);
	kfree(iio);
}
