// SPDX-License-Identifier: GPL-2.0-only
/*
 * Broadcom BCM4773 / BCM47752 SPI SSI transport and BBD char-device driver
 *
 * Exposes the Broadcom SPI Streaming Interface (SSI) byte stream used by
 * Samsung Exynos 9820 (Galaxy S10 / S10+) devices as /dev/ttyBCM along with:
 *   - Stock-compatible BBD char devices (misc, MISC_DYNAMIC_MINOR, mode 0660):
 *       /dev/bbd_patch    - firmware patch stream (EOF unless optional
 *                           device-local patch_firmware param is configured)
 *       /dev/bbd_control  - ASCII control-string channel (read/write/poll)
 *       /dev/bbd_sensor   - sensor-hub control/data channel (read/write/poll)
 *       /dev/bbd_reliable - reliable BBD packet shim (commented out in stock
 *                           lhd.conf; assumption/not-yet-measured on stock lhd)
 *   - Passive BBD Transport Layer (TL) RX framing sniffer and TX reliable
 *     frame encoder matching Documentation/beyond2lte/gnss-bcm4773.md
 *     (SOP B0 00, EOP B0 01, CRC-8 poly 0x4D nibble-swapped, SeqId/Flags,
 *     reliable tracking, RPC 0x21 sensor-response counter).
 *   - Sysfs controls for standby power-enable (gps_pwr_en / nStandby),
 *     handshake GPIOs, BBD control state, and TL framing statistics.
 *
 * Protocol constants, BBD char-device semantics, and handshake sequencing are
 * based on the GPL-2.0 Samsung/Broadcom BBD driver
 * (LineageOS/android_kernel_samsung_exynos9820 commit 4bcfb0263b21:
 * drivers/sensorhub/brcm/bbdpl/{bcm_gps_spi.c,bbd.c,bbd.h,bbd_rpc_lh.c}) and
 * the SM-G975F wake-source fix from Artur Szafraniec
 * (gangg111/S10Plus_Linux patch 0025: do not arm host_req as a system wakeup
 * source because the hub asserts it ~6 times/sec while GNSS is active).
 *
 * Verified Stock fact: neither stock bbd.c nor stock bcm_gps_spi.c defines
 * unlocked_ioctl on /dev/ttyBCM or /dev/bbd_*; /dev/bbd_control uses ASCII
 * command strings via write()/read()/poll(). Any unexpected ioctl is logged
 * (rate-limited) and rejected with -ENOTTY.
 */

#include <linux/atomic.h>
#include <linux/ctype.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/kfifo.h>
#include <linux/miscdevice.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_irq.h>
#include <linux/poll.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/unaligned.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#include "ssp_bcm477x_iio.h"
#include "ssp_bcm477x_tl.h"

/*
 * Broadcom SSI streaming control bytes (2-byte little-endian length):
 *   TX: SSI_MODE_FULL_DUPLEX (0x40) | SSI_WRITE_TRANS (0x00) |
 *       SSI_PCKT_2B_LENGTH (0x10) | SSI_FLOW_CONTROL_ENABLED (0x08) = 0x58
 *   RX: SSI_MODE_FULL_DUPLEX (0x40) | SSI_READ_TRANS (0x20) |
 *       SSI_PCKT_2B_LENGTH (0x10) = 0x70
 */
#define BCM477X_SSI_CMD_TX		0x58
#define BCM477X_SSI_CMD_RX		0x70
#define BCM477X_SSI_HDR_LEN		3
#define BCM477X_SSI_FC_LEN		2
#define BCM477X_SSI_MAX_PAYLOAD		2048
#define BCM477X_SSI_FRAME_BUF_SIZE	(BCM477X_SSI_HDR_LEN + \
					 BCM477X_SSI_MAX_PAYLOAD + \
					 BCM477X_SSI_FC_LEN)

#define BCM477X_RX_FIFO_SIZE		(32 * 1024)
#define BCM477X_BBD_FIFO_SIZE		(8 * 1024)
#define BCM477X_BBD_CTRL_MAX_WRITE	4096
#define BCM477X_BBD_CTRL_LOG_LEN	128

#define BCM477X_HELLO_TIMEOUT_MS	100
#define BCM477X_HELLO_PULSE_MS		20
#define BCM477X_TX_FC_RETRIES		8
#define BCM477X_RX_DRAIN_LIMIT		32

/* Stock BBD ASCII control strings (LineageOS exynos9820 bbd.h:53-78) */
#define BCM477X_BBD_CTRL_RESET_REQ	"BBD:RESET_REQ"
#define BCM477X_ESW_CTRL_READY		"ESW:READY"
#define BCM477X_ESW_CTRL_NOTREADY	"ESW:NOTREADY"
#define BCM477X_ESW_CTRL_CRASHED	"ESW:CRASHED"
#define BCM477X_BBD_CTRL_DEBUG_ON	"BBD:DEBUG=1"
#define BCM477X_BBD_CTRL_DEBUG_OFF	"BBD:DEBUG=0"
#define BCM477X_BBD_CTRL_PASSTHRU_ON	"BBD:PassThru=1"
#define BCM477X_BBD_CTRL_PASSTHRU_OFF	"BBD:PassThru=0"
#define BCM477X_SSI_DEBUG_ON		"SSI:DEBUG=1"
#define BCM477X_SSI_DEBUG_OFF		"SSI:DEBUG=0"
#define BCM477X_BBD_CTRL_SSI_PATCH_ON	"SSI:PassThru=1"
#define BCM477X_BBD_CTRL_SSI_PATCH_OFF	"SSI:PassThru=0"
#define BCM477X_GPSD_SENSOR_ON		"GPSD:SENSOR_ON"
#define BCM477X_GPSD_SENSOR_OFF		"GPSD:SENSOR_OFF"
#define BCM477X_BBD_CTRL_GPS_ON		"GPSD:CORE_ON"
#define BCM477X_BBD_CTRL_GPS_OFF	"GPSD:CORE_OFF"
#define BCM477X_BBD_CTRL_LHD_STOP	"LHD:STOP"

static char *patch_firmware = "";
module_param(patch_firmware, charp, 0644);
MODULE_PARM_DESC(patch_firmware,
		 "Optional device-local firmware filename under /lib/firmware served via /dev/bbd_patch (default empty = EOF)");

enum bcm477x_bbd_dev_id {
	BCM477X_BBD_PATCH = 0,
	BCM477X_BBD_URGENT_PATCH,
	BCM477X_BBD_CONTROL,
	BCM477X_BBD_SENSOR,
	BCM477X_BBD_RELIABLE,
	BCM477X_BBD_NR_DEVS,
};

struct bcm477x_ssi;

struct bcm477x_bbd_chan {
	struct bcm477x_ssi *parent;
	struct miscdevice misc;
	const char *name;
	bool exclusive;
	bool has_fifo;
	bool registered;
	atomic_t open_cnt;
	struct mutex rx_lock;
	DECLARE_KFIFO_PTR(rx_fifo, u8);
	wait_queue_head_t read_wait;
	atomic64_t rx_bytes;
	atomic64_t tx_bytes;
	atomic64_t ioctl_rejected;
};

struct bcm477x_ssi {
	struct spi_device *spi;
	struct miscdevice misc;
	struct regulator *vdd_mcu;

	struct gpio_desc *gps_pwr_en;
	struct gpio_desc *mcu_req;
	struct gpio_desc *mcu_resp;
	struct gpio_desc *host_req;
	struct gpio_desc *batch_wake;
	struct gpio_desc *shub_int;

	int host_req_irq;
	spinlock_t irq_lock;
	bool irq_enabled;
	bool opened;
	bool removing;
	atomic_t open_cnt;
	atomic64_t irq_count;

	int gps_pwr_val;
	int mcu_req_val;
	int batch_wake_val;

	struct workqueue_struct *wq;
	struct work_struct rx_work;

	struct mutex spi_lock;
	struct mutex rx_lock;
	DECLARE_KFIFO_PTR(rx_fifo, u8);
	wait_queue_head_t read_wait;

	u8 *tx_buf;
	u8 *rx_buf;

	/* BBD multi-device char nodes and transport-layer shim */
	struct bcm477x_bbd_chan bbd[BCM477X_BBD_NR_DEVS];

	struct mutex tl_lock;
	struct bcm477x_tl_parser *tl_parser;
	u8 *tl_tx_buf;

	struct mutex ctrl_lock;
	char last_ctrl_cmd[BCM477X_BBD_CTRL_LOG_LEN];
	bool esw_ready;
	bool bbd_passthru;
	bool ssi_passthru;
	bool bbd_debug;
	bool ssi_debug;
	bool gps_core_on;
	bool gps_sensor_on;
	atomic64_t ctrl_cmd_count;
	atomic64_t esw_crash_count;
	atomic64_t reset_req_count;
	atomic64_t sensor_writes_dropped;
	atomic64_t reliable_writes_dropped;
	atomic64_t patch_bytes_read;

	/* Stock /sys/bbd compatibility kobject and LHD killer attributes */
	struct kobject *bbd_kobj;
	bool lk_enabled;
	long lk_timeout_sec;

	struct mutex patch_lock;
	const struct firmware *patch_fw;

	struct bcm477x_ssp_iio *iio;
};

static inline struct bcm477x_ssi *misc_to_bcm(struct file *filp)
{
	return container_of(filp->private_data, struct bcm477x_ssi, misc);
}

static inline struct bcm477x_bbd_chan *misc_to_bbd(struct file *filp)
{
	return container_of(filp->private_data, struct bcm477x_bbd_chan, misc);
}

static void bcm477x_bbd_chan_reset_fifo(struct bcm477x_bbd_chan *chan)
{
	if (!chan->has_fifo)
		return;

	mutex_lock(&chan->rx_lock);
	kfifo_reset(&chan->rx_fifo);
	mutex_unlock(&chan->rx_lock);
}

static ssize_t bcm477x_bbd_chan_enqueue(struct bcm477x_bbd_chan *chan,
					const u8 *data, size_t len)
{
	unsigned int pushed;

	if (!chan->has_fifo || !len)
		return 0;

	mutex_lock(&chan->rx_lock);
	if (kfifo_avail(&chan->rx_fifo) < len) {
		mutex_unlock(&chan->rx_lock);
		dev_warn_ratelimited(&chan->parent->spi->dev,
				     "%s: rx_fifo full, dropping %zu bytes\n",
				     chan->name, len);
		return -ENOSPC;
	}
	pushed = kfifo_in(&chan->rx_fifo, data, len);
	mutex_unlock(&chan->rx_lock);

	wake_up_interruptible(&chan->read_wait);
	return pushed;
}

static int bcm477x_bbd_request_reset(struct bcm477x_ssi *priv)
{
	ssize_t ret;

	if (!priv)
		return -ENODEV;

	atomic64_inc(&priv->reset_req_count);
	ret = bcm477x_bbd_chan_enqueue(&priv->bbd[BCM477X_BBD_CONTROL],
				       (const u8 *)BCM477X_BBD_CTRL_RESET_REQ,
				       sizeof(BCM477X_BBD_CTRL_RESET_REQ));
	if (ret < 0)
		return ret;

	dev_info(&priv->spi->dev, "enqueued %s to /dev/bbd_control\n",
		 BCM477X_BBD_CTRL_RESET_REQ);
	return 0;
}

static int bcm477x_iio_send_ssp(void *ctx, const u8 *payload, size_t len)
{
	struct bcm477x_ssi *priv = ctx;
	u8 pkt[258];
	ssize_t ret;

	if (!priv || priv->removing || !len || len > 256)
		return -EINVAL;
	if (!READ_ONCE(priv->esw_ready) ||
	    atomic_read(&priv->bbd[BCM477X_BBD_SENSOR].open_cnt) <= 0)
		return -ENODEV;

	put_unaligned_le16((u16)len, pkt);
	memcpy(pkt + 2, payload, len);
	ret = bcm477x_bbd_chan_enqueue(&priv->bbd[BCM477X_BBD_SENSOR],
				       pkt, 2 + len);
	return ret < 0 ? (int)ret : 0;
}

static void bcm477x_tl_on_rpc(void *ctx, u16 rpc_id,
			      const u8 *body, size_t body_len)
{
	struct bcm477x_ssi *priv = ctx;

	if (rpc_id == BCM477X_RPC_SENSOR_RESPONSE) {
		priv->tl_parser->stats.rx_sensor_rpcs++;
		if (priv->iio)
			bcm477x_iio_on_rpc_response(priv->iio, body, body_len);
	}
}

static void bcm477x_tl_on_frame(void *ctx, const struct bcm477x_tl_frame *frame)
{
	struct bcm477x_ssi *priv = ctx;

	if (!(frame->flags & BCM477X_TL_FLAG_INTERNAL_PACKET) &&
	    frame->payload_len > 0) {
		bcm477x_tl_walk_rpcs(frame->payload, frame->payload_len,
				     bcm477x_tl_on_rpc, priv);

		/*
		 * Assumption [Not measured with stock lhd]: when /dev/ttyBCM is
		 * not open and /dev/bbd_reliable is open, deliver decoded
		 * reliable RX payloads to /dev/bbd_reliable's read queue.
		 * When /dev/ttyBCM is open, lhd owns the full raw TL stream and
		 * this parser operates strictly as a passive observer.
		 */
		if (!priv->opened && frame->has_rel_seq &&
		    atomic_read(&priv->bbd[BCM477X_BBD_RELIABLE].open_cnt) > 0)
			bcm477x_bbd_chan_enqueue(&priv->bbd[BCM477X_BBD_RELIABLE],
						 frame->payload,
						 frame->payload_len);
	}
}

static void bcm477x_tl_tap_rx(struct bcm477x_ssi *priv,
			      const u8 *data, size_t len)
{
	if (!priv->tl_parser || !len)
		return;

	mutex_lock(&priv->tl_lock);
	bcm477x_tl_parser_feed(priv->tl_parser, data, len,
			       bcm477x_tl_on_frame, priv);
	mutex_unlock(&priv->tl_lock);
}

static void bcm477x_irq_enable_locked(struct bcm477x_ssi *priv)
{
	if (priv->host_req_irq > 0 && !priv->irq_enabled &&
	    priv->opened && !priv->removing) {
		priv->irq_enabled = true;
		enable_irq(priv->host_req_irq);
	}
}

static void bcm477x_irq_disable_locked(struct bcm477x_ssi *priv)
{
	if (priv->host_req_irq > 0 && priv->irq_enabled) {
		priv->irq_enabled = false;
		disable_irq_nosync(priv->host_req_irq);
	}
}

static int bcm477x_hello(struct bcm477x_ssi *priv)
{
	int count;

	gpiod_set_value_cansleep(priv->mcu_req, 1);
	priv->mcu_req_val = 1;

	for (count = 0; count <= BCM477X_HELLO_TIMEOUT_MS; count++) {
		if (gpiod_get_value_cansleep(priv->mcu_resp) > 0)
			return 0;

		if (count > 0 && (count % BCM477X_HELLO_PULSE_MS) == 0) {
			gpiod_set_value_cansleep(priv->mcu_req, 0);
			usleep_range(1000, 1500);
			gpiod_set_value_cansleep(priv->mcu_req, 1);
		}

		usleep_range(1000, 1500);
	}

	gpiod_set_value_cansleep(priv->mcu_req, 0);
	priv->mcu_req_val = 0;
	dev_dbg(&priv->spi->dev, "MCU_REQ/MCU_RESP handshake timeout\n");
	return -ETIMEDOUT;
}

static void bcm477x_bye(struct bcm477x_ssi *priv)
{
	gpiod_set_value_cansleep(priv->mcu_req, 0);
	priv->mcu_req_val = 0;
}

static int bcm477x_spi_xfer(struct bcm477x_ssi *priv, size_t len)
{
	struct spi_transfer xfer = {
		.tx_buf = priv->tx_buf,
		.rx_buf = priv->rx_buf,
		.len = len,
		.bits_per_word = 8,
	};

	return spi_sync_transfer(priv->spi, &xfer, 1);
}

static void bcm477x_rx_deliver(struct bcm477x_ssi *priv,
			       const u8 *data, size_t len)
{
	if (!len)
		return;

	if (priv->opened) {
		size_t free_space, copied;

		mutex_lock(&priv->rx_lock);
		free_space = kfifo_avail(&priv->rx_fifo);
		copied = min(len, free_space);
		if (copied)
			kfifo_in(&priv->rx_fifo, data, copied);
		mutex_unlock(&priv->rx_lock);

		if (copied < len)
			dev_warn_ratelimited(&priv->spi->dev,
					     "rx_fifo overrun (%zu/%zu B dropped)\n",
					     len - copied, len);
		if (copied)
			wake_up_interruptible(&priv->read_wait);
	}

	bcm477x_tl_tap_rx(priv, data, len);
}

static int bcm477x_ssi_rx_once(struct bcm477x_ssi *priv)
{
	size_t avail, free_space, read_len, got;
	int ret;

	priv->tx_buf[0] = BCM477X_SSI_CMD_RX;
	priv->tx_buf[1] = 0;
	priv->tx_buf[2] = 0;

	ret = bcm477x_spi_xfer(priv, BCM477X_SSI_HDR_LEN);
	if (ret)
		return ret;

	avail = priv->rx_buf[1] | ((size_t)priv->rx_buf[2] << 8);
	if (!avail)
		return 0;

	read_len = min(avail, (size_t)BCM477X_SSI_MAX_PAYLOAD);

	if (priv->opened) {
		mutex_lock(&priv->rx_lock);
		free_space = kfifo_avail(&priv->rx_fifo);
		mutex_unlock(&priv->rx_lock);

		if (!free_space)
			return -ENOSPC;

		read_len = min(read_len, free_space);
	}

	priv->tx_buf[0] = BCM477X_SSI_CMD_RX;
	priv->tx_buf[1] = 0;
	priv->tx_buf[2] = 0;
	memset(&priv->tx_buf[BCM477X_SSI_HDR_LEN], 0, read_len);

	ret = bcm477x_spi_xfer(priv, BCM477X_SSI_HDR_LEN + read_len);
	if (ret)
		return ret;

	got = priv->rx_buf[1] | ((size_t)priv->rx_buf[2] << 8);
	if (got > read_len)
		got = read_len;

	if (got)
		bcm477x_rx_deliver(priv, &priv->rx_buf[BCM477X_SSI_HDR_LEN],
				   got);

	return got;
}

static void bcm477x_drain_rx_locked(struct bcm477x_ssi *priv)
{
	int loops, ret;

	for (loops = 0; loops < BCM477X_RX_DRAIN_LIMIT; loops++) {
		if (priv->removing)
			break;
		if (!priv->opened &&
		    atomic_read(&priv->bbd[BCM477X_BBD_RELIABLE].open_cnt) == 0)
			break;
		if (gpiod_get_value_cansleep(priv->host_req) <= 0)
			break;

		ret = bcm477x_ssi_rx_once(priv);
		if (ret <= 0)
			break;
	}
}

static ssize_t bcm477x_ssi_tx_chunk_locked(struct bcm477x_ssi *priv,
					   const u8 *data, size_t len)
{
	size_t offset = 0;
	int retries = 0;

	while (offset < len) {
		size_t remain = len - offset;
		size_t frame_len = BCM477X_SSI_HDR_LEN + remain +
				   BCM477X_SSI_FC_LEN;
		size_t accepted, nread, rx_got;
		int ret;

		priv->tx_buf[0] = BCM477X_SSI_CMD_TX;
		priv->tx_buf[1] = remain & 0xff;
		priv->tx_buf[2] = (remain >> 8) & 0xff;
		memcpy(&priv->tx_buf[BCM477X_SSI_HDR_LEN], data + offset,
		       remain);
		priv->tx_buf[BCM477X_SSI_HDR_LEN + remain] = 0;
		priv->tx_buf[BCM477X_SSI_HDR_LEN + remain + 1] = 0;

		ret = bcm477x_spi_xfer(priv, frame_len);
		if (ret)
			return ret;

		accepted = priv->rx_buf[BCM477X_SSI_HDR_LEN + remain] |
			   ((size_t)priv->rx_buf[BCM477X_SSI_HDR_LEN + remain + 1] << 8);
		if (accepted > remain) {
			dev_warn_ratelimited(&priv->spi->dev,
					     "SSI flow-control overflow (%zu > %zu)\n",
					     accepted, remain);
			return -EIO;
		}

		/*
		 * BCM477X_SSI_CMD_TX sets SSI_MODE_FULL_DUPLEX (0x40), so the
		 * hub simultaneously shifts pending RX data on MISO during the
		 * TX payload clocks (header rx_buf[1..2] = Nread, followed by
		 * min(Nread, remain) bytes before the 2-byte FC trailer).
		 */
		nread = priv->rx_buf[1] | ((size_t)priv->rx_buf[2] << 8);
		if (nread > BCM477X_SSI_MAX_PAYLOAD) {
			dev_warn_ratelimited(&priv->spi->dev,
					     "SSI full-duplex RX length overflow (%zu > %d)\n",
					     nread, BCM477X_SSI_MAX_PAYLOAD);
			nread = BCM477X_SSI_MAX_PAYLOAD;
		}
		rx_got = min(nread, remain);
		if (rx_got)
			bcm477x_rx_deliver(priv,
					   &priv->rx_buf[BCM477X_SSI_HDR_LEN],
					   rx_got);

		if (accepted == 0) {
			if (++retries > BCM477X_TX_FC_RETRIES)
				return offset ? (ssize_t)offset : -EAGAIN;
			usleep_range(1000, 2000);
			continue;
		}

		offset += accepted;
		retries = 0;
	}

	return offset;
}

static void bcm477x_rx_work_fn(struct work_struct *work)
{
	struct bcm477x_ssi *priv = container_of(work, struct bcm477x_ssi,
						rx_work);
	unsigned long flags;

	mutex_lock(&priv->spi_lock);
	if (priv->opened && !priv->removing &&
	    gpiod_get_value_cansleep(priv->host_req) > 0) {
		if (!bcm477x_hello(priv)) {
			bcm477x_drain_rx_locked(priv);
			bcm477x_bye(priv);
		}
	}
	mutex_unlock(&priv->spi_lock);

	spin_lock_irqsave(&priv->irq_lock, flags);
	bcm477x_irq_enable_locked(priv);
	spin_unlock_irqrestore(&priv->irq_lock, flags);
}

static irqreturn_t bcm477x_irq_handler(int irq, void *dev_id)
{
	struct bcm477x_ssi *priv = dev_id;
	unsigned long flags;

	atomic64_inc(&priv->irq_count);

	spin_lock_irqsave(&priv->irq_lock, flags);
	bcm477x_irq_disable_locked(priv);
	spin_unlock_irqrestore(&priv->irq_lock, flags);

	queue_work(priv->wq, &priv->rx_work);

	return IRQ_HANDLED;
}

static int bcm477x_open(struct inode *inode, struct file *filp)
{
	struct bcm477x_ssi *priv = misc_to_bcm(filp);
	unsigned long flags;

	if (priv->removing)
		return -ENODEV;

	if (atomic_cmpxchg(&priv->open_cnt, 0, 1) != 0)
		return -EBUSY;

	stream_open(inode, filp);

	mutex_lock(&priv->rx_lock);
	kfifo_reset(&priv->rx_fifo);
	mutex_unlock(&priv->rx_lock);

	mutex_lock(&priv->tl_lock);
	if (priv->tl_parser)
		bcm477x_tl_parser_reset_stream(priv->tl_parser);
	mutex_unlock(&priv->tl_lock);

	/*
	 * Do not arm host_req as a system wakeup source (no enable_irq_wake):
	 * while GNSS is active the BCM47752 raises host_req ~6 times/sec,
	 * which repeatedly pulls the AP out of suspend if armed for wake.
	 */
	spin_lock_irqsave(&priv->irq_lock, flags);
	priv->opened = true;
	bcm477x_irq_enable_locked(priv);
	spin_unlock_irqrestore(&priv->irq_lock, flags);

	return 0;
}

static int bcm477x_release(struct inode *inode, struct file *filp)
{
	struct bcm477x_ssi *priv = misc_to_bcm(filp);
	unsigned long flags;

	spin_lock_irqsave(&priv->irq_lock, flags);
	priv->opened = false;
	bcm477x_irq_disable_locked(priv);
	spin_unlock_irqrestore(&priv->irq_lock, flags);

	cancel_work_sync(&priv->rx_work);

	mutex_lock(&priv->spi_lock);
	bcm477x_bye(priv);
	mutex_unlock(&priv->spi_lock);

	atomic_set(&priv->open_cnt, 0);
	wake_up_interruptible_all(&priv->read_wait);

	return 0;
}

static ssize_t bcm477x_read(struct file *filp, char __user *buf,
			    size_t count, loff_t *ppos)
{
	struct bcm477x_ssi *priv = misc_to_bcm(filp);
	unsigned int copied = 0;
	int ret;

	if (!count)
		return 0;

	mutex_lock(&priv->rx_lock);
	while (kfifo_is_empty(&priv->rx_fifo)) {
		mutex_unlock(&priv->rx_lock);

		if (priv->removing)
			return -ENODEV;
		if (filp->f_flags & O_NONBLOCK)
			return -EAGAIN;

		ret = wait_event_interruptible(priv->read_wait,
					       priv->removing ||
					       !kfifo_is_empty(&priv->rx_fifo));
		if (ret)
			return ret;

		mutex_lock(&priv->rx_lock);
	}

	ret = kfifo_to_user(&priv->rx_fifo, buf, count, &copied);
	mutex_unlock(&priv->rx_lock);

	return ret ? ret : copied;
}

static ssize_t bcm477x_write(struct file *filp, const char __user *buf,
			     size_t count, loff_t *ppos)
{
	struct bcm477x_ssi *priv = misc_to_bcm(filp);
	u8 *kbuf;
	size_t written = 0;
	ssize_t ret = 0;

	if (priv->removing)
		return -ENODEV;
	if (!count)
		return 0;

	kbuf = kmalloc(min(count, (size_t)BCM477X_SSI_MAX_PAYLOAD), GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	mutex_lock(&priv->spi_lock);
	ret = bcm477x_hello(priv);
	if (ret)
		goto out_unlock;

	while (written < count) {
		size_t chunk = min(count - written,
				   (size_t)BCM477X_SSI_MAX_PAYLOAD);

		if (copy_from_user(kbuf, buf + written, chunk)) {
			ret = -EFAULT;
			break;
		}

		ret = bcm477x_ssi_tx_chunk_locked(priv, kbuf, chunk);
		if (ret < 0)
			break;

		written += ret;
		if ((size_t)ret < chunk)
			break;
	}

	bcm477x_drain_rx_locked(priv);
	bcm477x_bye(priv);

out_unlock:
	mutex_unlock(&priv->spi_lock);
	kfree(kbuf);

	return written ? (ssize_t)written : ret;
}

static __poll_t bcm477x_poll(struct file *filp, poll_table *wait)
{
	struct bcm477x_ssi *priv = misc_to_bcm(filp);
	__poll_t mask = EPOLLOUT | EPOLLWRNORM;

	poll_wait(filp, &priv->read_wait, wait);

	if (priv->removing)
		return EPOLLHUP | EPOLLERR;

	mutex_lock(&priv->rx_lock);
	if (!kfifo_is_empty(&priv->rx_fifo))
		mask |= EPOLLIN | EPOLLRDNORM;
	mutex_unlock(&priv->rx_lock);

	return mask;
}

static const struct file_operations bcm477x_fops = {
	.owner = THIS_MODULE,
	.open = bcm477x_open,
	.release = bcm477x_release,
	.read = bcm477x_read,
	.write = bcm477x_write,
	.poll = bcm477x_poll,
};

/*
 * BBD multi-device char-device layer (/dev/bbd_patch, /dev/bbd_control,
 * /dev/bbd_sensor, /dev/bbd_reliable).
 */

static long bcm477x_bbd_ioctl(struct file *filp, unsigned int cmd,
			      unsigned long arg)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);

	/*
	 * Stock bbd.c (LineageOS exynos9820 @ 4bcfb0263b21) defines no
	 * unlocked_ioctl handlers on any /dev/bbd_* device. Log any unexpected
	 * ioctl (rate-limited) for bring-up diagnostics and return -ENOTTY.
	 */
	atomic64_inc(&chan->ioctl_rejected);
	dev_info_ratelimited(&chan->parent->spi->dev,
			     "%s: unsupported ioctl 0x%08x\n",
			     chan->name, cmd);
	return -ENOTTY;
}

static int bcm477x_bbd_fifo_open(struct inode *inode, struct file *filp)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;

	if (priv->removing)
		return -ENODEV;

	if (chan->exclusive) {
		if (atomic_cmpxchg(&chan->open_cnt, 0, 1) != 0)
			return -EBUSY;
		bcm477x_bbd_chan_reset_fifo(chan);
	} else {
		if (atomic_inc_return(&chan->open_cnt) == 1)
			bcm477x_bbd_chan_reset_fifo(chan);
	}

	stream_open(inode, filp);
	dev_dbg(&priv->spi->dev, "%s: opened (open_cnt=%d)\n",
		chan->name, atomic_read(&chan->open_cnt));
	if (chan == &priv->bbd[BCM477X_BBD_SENSOR] && priv->iio &&
	    READ_ONCE(priv->esw_ready))
		bcm477x_iio_on_esw_ready(priv->iio);
	return 0;
}

static int bcm477x_bbd_fifo_release(struct inode *inode, struct file *filp)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;

	if (chan->exclusive)
		atomic_set(&chan->open_cnt, 0);
	else
		atomic_dec(&chan->open_cnt);

	if (chan == &priv->bbd[BCM477X_BBD_SENSOR] && priv->iio)
		bcm477x_iio_on_esw_down(priv->iio);

	wake_up_interruptible_all(&chan->read_wait);
	dev_dbg(&priv->spi->dev, "%s: released (open_cnt=%d)\n",
		chan->name, atomic_read(&chan->open_cnt));
	return 0;
}

/*
 * Blocking read sleeps interruptibly when the channel FIFO is empty and
 * O_NONBLOCK read returns -EAGAIN (matching standard char-device / PTY
 * semantics used by Reference bbd_bridge.py so lhd never EOF-spins).
 */
static ssize_t bcm477x_bbd_fifo_read(struct file *filp, char __user *buf,
				     size_t count, loff_t *ppos)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	unsigned int copied = 0;
	int ret;

	if (!count)
		return 0;

	mutex_lock(&chan->rx_lock);
	while (kfifo_is_empty(&chan->rx_fifo)) {
		mutex_unlock(&chan->rx_lock);

		if (priv->removing)
			return -ENODEV;
		if (filp->f_flags & O_NONBLOCK)
			return -EAGAIN;

		ret = wait_event_interruptible(chan->read_wait,
					       priv->removing ||
					       !kfifo_is_empty(&chan->rx_fifo));
		if (ret)
			return ret;

		mutex_lock(&chan->rx_lock);
	}

	ret = kfifo_to_user(&chan->rx_fifo, buf, count, &copied);
	mutex_unlock(&chan->rx_lock);

	if (!ret && copied)
		atomic64_add(copied, &chan->rx_bytes);

	return ret ? ret : copied;
}

static __poll_t bcm477x_bbd_fifo_poll(struct file *filp, poll_table *wait)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	__poll_t mask = EPOLLOUT | EPOLLWRNORM;

	poll_wait(filp, &chan->read_wait, wait);

	if (priv->removing)
		return EPOLLHUP | EPOLLERR;

	mutex_lock(&chan->rx_lock);
	if (!kfifo_is_empty(&chan->rx_fifo))
		mask |= EPOLLIN | EPOLLRDNORM;
	mutex_unlock(&chan->rx_lock);

	return mask;
}

static void bcm477x_sanitize_ctrl_str(char *dst, size_t dst_size,
				      const char *src, size_t src_len)
{
	size_t i, out = 0;

	if (!dst_size)
		return;

	for (i = 0; i < src_len && out + 1 < dst_size; i++) {
		unsigned char c = src[i];

		if (c == '\0')
			break;
		if (c == '\r' || c == '\n')
			continue;
		dst[out++] = isprint(c) ? (char)c : '.';
	}
	dst[out] = '\0';
}

/*
 * Parse stock ASCII control strings written by lhd to /dev/bbd_control
 * (Stock: drivers/sensorhub/brcm/bbdpl/bbd.c:494-573, bbd.h:53-78).
 */
static void bcm477x_handle_bbd_control(struct bcm477x_ssi *priv,
				       const char *raw, size_t len)
{
	char cmd[BCM477X_BBD_CTRL_LOG_LEN];

	bcm477x_sanitize_ctrl_str(cmd, sizeof(cmd), raw, len);

	mutex_lock(&priv->ctrl_lock);
	strscpy(priv->last_ctrl_cmd, cmd, sizeof(priv->last_ctrl_cmd));

	if (strstr(cmd, BCM477X_ESW_CTRL_READY)) {
		priv->esw_ready = true;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
		if (priv->iio &&
		    atomic_read(&priv->bbd[BCM477X_BBD_SENSOR].open_cnt) > 0)
			bcm477x_iio_on_esw_ready(priv->iio);
	} else if (strstr(cmd, BCM477X_ESW_CTRL_NOTREADY)) {
		priv->esw_ready = false;
		if (priv->iio)
			bcm477x_iio_on_esw_down(priv->iio);
		bcm477x_bbd_chan_reset_fifo(&priv->bbd[BCM477X_BBD_SENSOR]);
		mutex_lock(&priv->tl_lock);
		if (priv->tl_parser)
			bcm477x_tl_parser_reset_stream(priv->tl_parser);
		mutex_unlock(&priv->tl_lock);
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_ESW_CTRL_CRASHED)) {
		priv->esw_ready = false;
		if (priv->iio)
			bcm477x_iio_on_esw_down(priv->iio);
		atomic64_inc(&priv->esw_crash_count);
		bcm477x_bbd_chan_reset_fifo(&priv->bbd[BCM477X_BBD_SENSOR]);
		mutex_lock(&priv->tl_lock);
		if (priv->tl_parser)
			bcm477x_tl_parser_reset_stream(priv->tl_parser);
		mutex_unlock(&priv->tl_lock);
		dev_warn(&priv->spi->dev, "bbd_control: ESW crash reported (%s)\n",
			 cmd);
		/*
		 * In stock bbd.c:477, an MCU crash triggers bbd_mcu_reset():
		 * if lhd killer is not active, bbd_mcu_reset() delivers
		 * BBD:RESET_REQ into /dev/bbd_control's read queue so lhd
		 * executes the hardware MCU power-cycle sequence via
		 * gps_pwr_en rather than spinning in an unrecovered crash loop.
		 */
		bcm477x_bbd_request_reset(priv);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_SSI_PATCH_ON)) {
		priv->ssi_passthru = true;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_SSI_PATCH_OFF)) {
		priv->ssi_passthru = false;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_PASSTHRU_ON)) {
		priv->bbd_passthru = true;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_PASSTHRU_OFF)) {
		priv->bbd_passthru = false;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_DEBUG_ON)) {
		priv->bbd_debug = true;
	} else if (strstr(cmd, BCM477X_BBD_CTRL_DEBUG_OFF)) {
		priv->bbd_debug = false;
	} else if (strstr(cmd, BCM477X_SSI_DEBUG_ON)) {
		priv->ssi_debug = true;
	} else if (strstr(cmd, BCM477X_SSI_DEBUG_OFF)) {
		priv->ssi_debug = false;
	} else if (strstr(cmd, BCM477X_BBD_CTRL_GPS_ON)) {
		priv->gps_core_on = true;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_GPS_OFF)) {
		priv->gps_core_on = false;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_GPSD_SENSOR_ON)) {
		priv->gps_sensor_on = true;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_GPSD_SENSOR_OFF)) {
		priv->gps_sensor_on = false;
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_LHD_STOP)) {
		priv->esw_ready = false;
		if (priv->iio)
			bcm477x_iio_on_esw_down(priv->iio);
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else if (strstr(cmd, BCM477X_BBD_CTRL_RESET_REQ)) {
		/*
		 * In stock bbd.c:477, BBD:RESET_REQ flows kernel -> lhd via
		 * bbd_control read_buf; if userspace writes it, record and log
		 * without colliding with lhd's own gps_pwr_en sequencing.
		 */
		atomic64_inc(&priv->reset_req_count);
		dev_info(&priv->spi->dev, "bbd_control: %s\n", cmd);
	} else {
		dev_info_ratelimited(&priv->spi->dev,
				     "bbd_control: cmd '%s' (%zu B)\n",
				     cmd, len);
	}

	mutex_unlock(&priv->ctrl_lock);
	atomic64_inc(&priv->ctrl_cmd_count);
}

static ssize_t bcm477x_bbd_control_write(struct file *filp,
					 const char __user *buf,
					 size_t count, loff_t *ppos)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	char *kbuf;

	if (priv->removing)
		return -ENODEV;
	if (!count)
		return 0;
	if (count >= BCM477X_BBD_CTRL_MAX_WRITE)
		return -EINVAL;

	kbuf = kmalloc(count + 1, GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	if (copy_from_user(kbuf, buf, count)) {
		kfree(kbuf);
		return -EFAULT;
	}
	kbuf[count] = '\0';

	bcm477x_handle_bbd_control(priv, kbuf, count);
	atomic64_add(count, &chan->tx_bytes);
	kfree(kbuf);

	return count;
}

static const struct file_operations bcm477x_bbd_control_fops = {
	.owner = THIS_MODULE,
	.open = bcm477x_bbd_fifo_open,
	.release = bcm477x_bbd_fifo_release,
	.read = bcm477x_bbd_fifo_read,
	.write = bcm477x_bbd_control_write,
	.poll = bcm477x_bbd_fifo_poll,
	.unlocked_ioctl = bcm477x_bbd_ioctl,
};

static ssize_t bcm477x_bbd_sensor_write(struct file *filp,
					const char __user *buf,
					size_t count, loff_t *ppos)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;

	/*
	 * Stock bbd.c:1211 sets .write = NULL on /dev/bbd_sensor because stock
	 * bcm_gps_spi.c feeds RX sensor RPCs directly in-kernel via
	 * bbd_parse_asic_data(). Reference bbd_bridge.py accepts writes on its
	 * bbd_sensor PTY and logs/discards them. Accept and count writes safely
	 * here so lhd never hits -EINVAL if it writes to LheBbdSensor.
	 */
	if (priv->removing)
		return -ENODEV;
	if (!count)
		return 0;

	atomic64_add(count, &chan->tx_bytes);
	atomic64_inc(&priv->sensor_writes_dropped);
	if (priv->bbd_debug)
		dev_dbg_ratelimited(&priv->spi->dev,
				    "bbd_sensor: discarded %zu-byte write\n",
				    count);
	return count;
}

static const struct file_operations bcm477x_bbd_sensor_fops = {
	.owner = THIS_MODULE,
	.open = bcm477x_bbd_fifo_open,
	.release = bcm477x_bbd_fifo_release,
	.read = bcm477x_bbd_fifo_read,
	.write = bcm477x_bbd_sensor_write,
	.poll = bcm477x_bbd_fifo_poll,
	.unlocked_ioctl = bcm477x_bbd_ioctl,
};

static ssize_t bcm477x_bbd_reliable_write(struct file *filp,
					  const char __user *buf,
					  size_t count, loff_t *ppos)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	u8 details[16] = { 0 };
	u8 *payload;
	size_t sent = 0;
	int wire_len;
	ssize_t ret;

	/*
	 * Assumption [Not measured with stock lhd]: /dev/bbd_reliable is absent
	 * from stock exynos9820 bbd.c and commented out in stock lhd.conf.
	 * When /dev/ttyBCM is open (lhd or s10-bbd-probe owns the BBD SeqId
	 * stream) or the hub is powered off, discard writes cleanly without
	 * injecting conflicting SeqIds onto SPI17. Otherwise, wrap the payload
	 * into a BBD FLAG_RELIABLE_PACKET frame and transmit over SSI.
	 */
	if (priv->removing)
		return -ENODEV;
	if (!count)
		return 0;
	if (count > BCM477X_TL_MAX_PAYLOAD)
		return -EINVAL;

	if (atomic_read(&priv->open_cnt) > 0 || !priv->gps_pwr_val) {
		atomic64_add(count, &chan->tx_bytes);
		atomic64_inc(&priv->reliable_writes_dropped);
		dev_dbg_ratelimited(&priv->spi->dev,
				    "bbd_reliable: discarded %zu B (ttyBCM_open=%d, gps_pwr_en=%d)\n",
				    count, atomic_read(&priv->open_cnt),
				    priv->gps_pwr_val);
		return count;
	}

	payload = kmalloc(count, GFP_KERNEL);
	if (!payload)
		return -ENOMEM;

	if (copy_from_user(payload, buf, count)) {
		kfree(payload);
		return -EFAULT;
	}

	mutex_lock(&priv->tl_lock);
	details[1] = priv->tl_parser->stats.tx_rel_seq;
	wire_len = bcm477x_tl_build_frame(priv->tl_tx_buf,
					  BCM477X_TL_MAX_WIRE_FRAME,
					  priv->tl_parser->stats.tx_seq,
					  BCM477X_TL_FLAG_RELIABLE_PACKET,
					  details, payload, count);
	if (wire_len > 0) {
		priv->tl_parser->stats.tx_seq++;
		priv->tl_parser->stats.tx_rel_seq++;
		priv->tl_parser->stats.tx_reliable_frames++;
	}
	mutex_unlock(&priv->tl_lock);
	kfree(payload);

	if (wire_len < 0)
		return wire_len;

	mutex_lock(&priv->spi_lock);
	ret = bcm477x_hello(priv);
	if (ret) {
		mutex_unlock(&priv->spi_lock);
		return ret;
	}

	while (sent < (size_t)wire_len) {
		size_t chunk = min((size_t)wire_len - sent,
				   (size_t)BCM477X_SSI_MAX_PAYLOAD);

		ret = bcm477x_ssi_tx_chunk_locked(priv,
						  priv->tl_tx_buf + sent,
						  chunk);
		if (ret < 0)
			break;
		sent += ret;
		if ((size_t)ret < chunk)
			break;
	}

	bcm477x_drain_rx_locked(priv);
	bcm477x_bye(priv);
	mutex_unlock(&priv->spi_lock);

	if (ret < 0)
		return ret;

	atomic64_add(count, &chan->tx_bytes);
	return count;
}

static const struct file_operations bcm477x_bbd_reliable_fops = {
	.owner = THIS_MODULE,
	.open = bcm477x_bbd_fifo_open,
	.release = bcm477x_bbd_fifo_release,
	.read = bcm477x_bbd_fifo_read,
	.write = bcm477x_bbd_reliable_write,
	.poll = bcm477x_bbd_fifo_poll,
	.unlocked_ioctl = bcm477x_bbd_ioctl,
};

static int bcm477x_bbd_patch_open(struct inode *inode, struct file *filp)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	int ret;

	if (priv->removing)
		return -ENODEV;

	if (atomic_cmpxchg(&chan->open_cnt, 0, 1) != 0)
		return -EBUSY;

	filp->f_pos = 0;

	/*
	 * No proprietary firmware blob is embedded in this driver. By default
	 * patch_firmware is empty and /dev/bbd_patch returns immediate EOF (0).
	 * If the user explicitly passes a device-local filename under
	 * /lib/firmware via patch_firmware=..., load it with
	 * request_firmware_direct() (no userspace helper stall) and fall back
	 * cleanly to EOF if absent.
	 */
	mutex_lock(&priv->patch_lock);
	kernel_param_lock(THIS_MODULE);
	if (patch_firmware && patch_firmware[0] != '\0') {
		ret = request_firmware_direct(&priv->patch_fw, patch_firmware,
					      &priv->spi->dev);
		if (ret) {
			priv->patch_fw = NULL;
			dev_info(&priv->spi->dev,
				 "bbd_patch: firmware '%s' unavailable (%d), serving EOF\n",
				 patch_firmware, ret);
		} else {
			dev_info(&priv->spi->dev,
				 "bbd_patch: loaded '%s' (%zu bytes)\n",
				 patch_firmware, priv->patch_fw->size);
		}
	}
	kernel_param_unlock(THIS_MODULE);
	mutex_unlock(&priv->patch_lock);

	return 0;
}

static int bcm477x_bbd_patch_release(struct inode *inode, struct file *filp)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;

	mutex_lock(&priv->patch_lock);
	if (priv->patch_fw) {
		release_firmware(priv->patch_fw);
		priv->patch_fw = NULL;
	}
	mutex_unlock(&priv->patch_lock);

	atomic_set(&chan->open_cnt, 0);
	return 0;
}

static ssize_t bcm477x_bbd_patch_read(struct file *filp, char __user *buf,
				      size_t count, loff_t *ppos)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	size_t rd_size;

	if (priv->removing)
		return -ENODEV;

	mutex_lock(&priv->patch_lock);
	if (!priv->patch_fw || *ppos < 0 ||
	    (size_t)*ppos >= priv->patch_fw->size) {
		*ppos = 0;
		mutex_unlock(&priv->patch_lock);
		return 0;
	}

	rd_size = min(count, priv->patch_fw->size - (size_t)*ppos);
	if (copy_to_user(buf, priv->patch_fw->data + *ppos, rd_size)) {
		mutex_unlock(&priv->patch_lock);
		return -EFAULT;
	}

	*ppos += rd_size;
	mutex_unlock(&priv->patch_lock);

	atomic64_add(rd_size, &chan->rx_bytes);
	atomic64_add(rd_size, &priv->patch_bytes_read);
	return rd_size;
}

static loff_t bcm477x_bbd_patch_llseek(struct file *filp, loff_t offset,
				       int whence)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;
	loff_t size;

	mutex_lock(&priv->patch_lock);
	size = priv->patch_fw ? (loff_t)priv->patch_fw->size : 0;
	mutex_unlock(&priv->patch_lock);

	return fixed_size_llseek(filp, offset, whence, size);
}

static const struct file_operations bcm477x_bbd_patch_fops = {
	.owner = THIS_MODULE,
	.open = bcm477x_bbd_patch_open,
	.release = bcm477x_bbd_patch_release,
	.read = bcm477x_bbd_patch_read,
	.llseek = bcm477x_bbd_patch_llseek,
	.unlocked_ioctl = bcm477x_bbd_ioctl,
};

static int bcm477x_bbd_urgent_patch_open(struct inode *inode, struct file *filp)
{
	struct bcm477x_bbd_chan *chan = misc_to_bbd(filp);
	struct bcm477x_ssi *priv = chan->parent;

	if (priv->removing)
		return -ENODEV;

	stream_open(inode, filp);
	return 0;
}

static ssize_t bcm477x_bbd_urgent_patch_read(struct file *filp, char __user *buf,
					     size_t count, loff_t *ppos)
{
	/*
	 * Stock Samsung bbd.c:852 reads /spu/sensorhub/urgent.patch and
	 * verifies it with SPU. On mainline without an urgent patch file,
	 * return EOF (0 bytes) immediately, matching stock behavior.
	 */
	return 0;
}

static const struct file_operations bcm477x_bbd_urgent_patch_fops = {
	.owner = THIS_MODULE,
	.open = bcm477x_bbd_urgent_patch_open,
	.read = bcm477x_bbd_urgent_patch_read,
	.unlocked_ioctl = bcm477x_bbd_ioctl,
};

struct bcm477x_bbd_dev_spec {
	const char *name;
	const struct file_operations *fops;
	bool exclusive;
	bool has_fifo;
};

static const struct bcm477x_bbd_dev_spec bcm477x_bbd_specs[BCM477X_BBD_NR_DEVS] = {
	[BCM477X_BBD_PATCH] = {
		.name = "bbd_patch",
		.fops = &bcm477x_bbd_patch_fops,
		.exclusive = true,
		.has_fifo = false,
	},
	[BCM477X_BBD_URGENT_PATCH] = {
		.name = "bbd_urgent_patch",
		.fops = &bcm477x_bbd_urgent_patch_fops,
		.exclusive = false,
		.has_fifo = false,
	},
	[BCM477X_BBD_CONTROL] = {
		.name = "bbd_control",
		.fops = &bcm477x_bbd_control_fops,
		.exclusive = false,
		.has_fifo = true,
	},
	[BCM477X_BBD_SENSOR] = {
		.name = "bbd_sensor",
		.fops = &bcm477x_bbd_sensor_fops,
		.exclusive = true,
		.has_fifo = true,
	},
	[BCM477X_BBD_RELIABLE] = {
		.name = "bbd_reliable",
		.fops = &bcm477x_bbd_reliable_fops,
		.exclusive = true,
		.has_fifo = true,
	},
};

static int bcm477x_bbd_register_devs(struct bcm477x_ssi *priv)
{
	int i, ret;

	for (i = 0; i < BCM477X_BBD_NR_DEVS; i++) {
		struct bcm477x_bbd_chan *chan = &priv->bbd[i];
		const struct bcm477x_bbd_dev_spec *spec = &bcm477x_bbd_specs[i];

		chan->parent = priv;
		chan->name = spec->name;
		chan->exclusive = spec->exclusive;
		chan->has_fifo = spec->has_fifo;
		atomic_set(&chan->open_cnt, 0);
		mutex_init(&chan->rx_lock);
		init_waitqueue_head(&chan->read_wait);

		if (chan->has_fifo) {
			ret = kfifo_alloc(&chan->rx_fifo,
					  BCM477X_BBD_FIFO_SIZE, GFP_KERNEL);
			if (ret)
				goto err_unwind;
		}

		chan->misc.minor = MISC_DYNAMIC_MINOR;
		chan->misc.name = spec->name;
		chan->misc.fops = spec->fops;
		chan->misc.parent = &priv->spi->dev;
		chan->misc.mode = 0660;

		ret = misc_register(&chan->misc);
		if (ret) {
			dev_err(&priv->spi->dev,
				"failed to register /dev/%s: %d\n",
				spec->name, ret);
			if (chan->has_fifo)
				kfifo_free(&chan->rx_fifo);
			goto err_unwind;
		}
		chan->registered = true;
	}

	return 0;

err_unwind:
	while (--i >= 0) {
		struct bcm477x_bbd_chan *chan = &priv->bbd[i];

		if (chan->registered) {
			misc_deregister(&chan->misc);
			chan->registered = false;
		}
		if (chan->has_fifo)
			kfifo_free(&chan->rx_fifo);
	}
	return ret;
}

static void bcm477x_bbd_unregister_devs(struct bcm477x_ssi *priv)
{
	int i;

	for (i = BCM477X_BBD_NR_DEVS - 1; i >= 0; i--) {
		struct bcm477x_bbd_chan *chan = &priv->bbd[i];

		wake_up_interruptible_all(&chan->read_wait);
		if (chan->registered) {
			misc_deregister(&chan->misc);
			chan->registered = false;
		}
		if (chan->has_fifo)
			kfifo_free(&chan->rx_fifo);
	}
}

/* Sysfs diagnostics and power-enable controls */

static ssize_t gps_pwr_en_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", priv->gps_pwr_val);
}

static ssize_t gps_pwr_en_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);
	bool val;
	int ret;

	ret = kstrtobool(buf, &val);
	if (ret)
		return ret;

	mutex_lock(&priv->spi_lock);
	if (!val) {
		gpiod_set_value_cansleep(priv->mcu_req, 0);
		priv->mcu_req_val = 0;
	}
	gpiod_set_value_cansleep(priv->gps_pwr_en, val ? 1 : 0);
	priv->gps_pwr_val = val ? 1 : 0;
	mutex_unlock(&priv->spi_lock);

	if (val) {
		mutex_lock(&priv->tl_lock);
		if (priv->tl_parser)
			bcm477x_tl_parser_reset_stream(priv->tl_parser);
		mutex_unlock(&priv->tl_lock);
	}

	return count;
}
static DEVICE_ATTR_RW(gps_pwr_en);

static ssize_t mcu_req_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", priv->mcu_req_val);
}

static ssize_t mcu_req_store(struct device *dev,
			     struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);
	bool val;
	int ret;

	ret = kstrtobool(buf, &val);
	if (ret)
		return ret;

	mutex_lock(&priv->spi_lock);
	gpiod_set_value_cansleep(priv->mcu_req, val ? 1 : 0);
	priv->mcu_req_val = val ? 1 : 0;
	mutex_unlock(&priv->spi_lock);

	return count;
}
static DEVICE_ATTR_RW(mcu_req);

static ssize_t mcu_resp_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n",
			  gpiod_get_value_cansleep(priv->mcu_resp));
}
static DEVICE_ATTR_RO(mcu_resp);

static ssize_t host_req_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n",
			  gpiod_get_value_cansleep(priv->host_req));
}
static DEVICE_ATTR_RO(host_req);

static ssize_t shub_int_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	if (!priv->shub_int)
		return sysfs_emit(buf, "-1\n");

	return sysfs_emit(buf, "%d\n",
			  gpiod_get_value_cansleep(priv->shub_int));
}
static DEVICE_ATTR_RO(shub_int);

static ssize_t batch_wake_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	if (!priv->batch_wake)
		return sysfs_emit(buf, "-1\n");

	return sysfs_emit(buf, "%d\n", priv->batch_wake_val);
}

static ssize_t batch_wake_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);
	bool val;
	int ret;

	if (!priv->batch_wake)
		return -ENODEV;

	ret = kstrtobool(buf, &val);
	if (ret)
		return ret;

	gpiod_set_value_cansleep(priv->batch_wake, val ? 1 : 0);
	priv->batch_wake_val = val ? 1 : 0;

	return count;
}
static DEVICE_ATTR_RW(batch_wake);

static ssize_t irq_count_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%lld\n", atomic64_read(&priv->irq_count));
}
static DEVICE_ATTR_RO(irq_count);

static ssize_t bbd_control_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);
	char last_cmd[BCM477X_BBD_CTRL_LOG_LEN];
	bool esw_ready, bbd_pt, ssi_pt, gps_core, gps_sensor;

	mutex_lock(&priv->ctrl_lock);
	strscpy(last_cmd, priv->last_ctrl_cmd, sizeof(last_cmd));
	esw_ready = priv->esw_ready;
	bbd_pt = priv->bbd_passthru;
	ssi_pt = priv->ssi_passthru;
	gps_core = priv->gps_core_on;
	gps_sensor = priv->gps_sensor_on;
	mutex_unlock(&priv->ctrl_lock);

	return sysfs_emit(buf,
			  "esw_ready=%d bbd_passthru=%d ssi_passthru=%d gps_core_on=%d gps_sensor_on=%d ctrl_cmds=%lld esw_crashes=%lld reset_reqs=%lld last_cmd=%s\n",
			  esw_ready, bbd_pt, ssi_pt, gps_core, gps_sensor,
			  atomic64_read(&priv->ctrl_cmd_count),
			  atomic64_read(&priv->esw_crash_count),
			  atomic64_read(&priv->reset_req_count),
			  last_cmd[0] ? last_cmd : "none");
}

/*
 * Enqueue a NUL-terminated control string into /dev/bbd_control's read FIFO
 * (kernel -> lhd direction, e.g. BBD:RESET_REQ, GPSD:SENSOR_ON).
 * Always returns count on success (never 0) to prevent shell echo retry hangs.
 */
static ssize_t bbd_control_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);
	char msg[BCM477X_BBD_CTRL_LOG_LEN];
	ssize_t ret;

	if (!count)
		return -EINVAL;

	bcm477x_sanitize_ctrl_str(msg, sizeof(msg), buf, count);
	if (!msg[0])
		return -EINVAL;

	ret = bcm477x_bbd_chan_enqueue(&priv->bbd[BCM477X_BBD_CONTROL],
				       (const u8 *)msg, strlen(msg) + 1);
	if (ret < 0)
		return ret;

	return count;
}
static DEVICE_ATTR_RW(bbd_control);

static ssize_t bbd_stats_show(struct device *dev,
			      struct device_attribute *attr, char *buf)
{
	struct bcm477x_ssi *priv = dev_get_drvdata(dev);
	struct bcm477x_tl_stats st;
	s64 ioctl_rej = 0;
	int i;

	mutex_lock(&priv->tl_lock);
	st = priv->tl_parser->stats;
	mutex_unlock(&priv->tl_lock);

	for (i = 0; i < BCM477X_BBD_NR_DEVS; i++)
		ioctl_rej += atomic64_read(&priv->bbd[i].ioctl_rejected);

	return sysfs_emit(buf,
			  "rx_frames=%llu rx_bad_crc=%llu rx_bad_escape=%llu rx_overflow=%llu rx_bad_len=%llu rx_reliable=%llu rx_rel_ack=%llu rx_rel_nack=%llu rx_internal=%llu rx_sensor_rpcs=%llu tx_reliable=%llu synced=%d last_rx_seq=%u last_rx_rel=%u patch_bytes_read=%lld sensor_writes_dropped=%lld reliable_writes_dropped=%lld ioctl_rejected=%lld\n",
			  st.rx_frames, st.rx_bad_crc, st.rx_bad_escape,
			  st.rx_overflow, st.rx_bad_len,
			  st.rx_reliable_frames, st.rx_reliable_acks,
			  st.rx_reliable_nacks, st.rx_internal_frames,
			  st.rx_sensor_rpcs, st.tx_reliable_frames,
			  st.synced, st.last_rx_seq, st.last_rx_rel,
			  atomic64_read(&priv->patch_bytes_read),
			  atomic64_read(&priv->sensor_writes_dropped),
			  atomic64_read(&priv->reliable_writes_dropped),
			  ioctl_rej);
}
static DEVICE_ATTR_RO(bbd_stats);

static struct attribute *bcm477x_attrs[] = {
	&dev_attr_gps_pwr_en.attr,
	&dev_attr_mcu_req.attr,
	&dev_attr_mcu_resp.attr,
	&dev_attr_host_req.attr,
	&dev_attr_shub_int.attr,
	&dev_attr_batch_wake.attr,
	&dev_attr_irq_count.attr,
	&dev_attr_bbd_control.attr,
	&dev_attr_bbd_stats.attr,
	NULL,
};
ATTRIBUTE_GROUPS(bcm477x);

static struct bcm477x_ssi *bcm477x_primary_priv;

/*
 * Stock /sys/bbd compatibility sysfs interface:
 * Stock exynos9820 bbd.c creates /sys/bbd with attributes lk_enable,
 * lk_timeout, bbd, and pl. Stock lhd opens /sys/bbd/lk_enable on startup
 * to manage the LHD killer watchdog timer.
 */
static ssize_t bcm477x_sysfs_lk_enable_show(struct kobject *kobj,
					     struct kobj_attribute *attr,
					     char *buf)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;
	bool enabled = false;

	if (priv) {
		mutex_lock(&priv->ctrl_lock);
		enabled = priv->lk_enabled;
		mutex_unlock(&priv->ctrl_lock);
	}

	return sysfs_emit(buf, "lhd killer %s\n",
			  enabled ? "enabled" : "disabled");
}

static ssize_t bcm477x_sysfs_lk_enable_store(struct kobject *kobj,
					      struct kobj_attribute *attr,
					      const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;

	if (!count)
		return -EINVAL;

	if (priv) {
		mutex_lock(&priv->ctrl_lock);
		priv->lk_enabled = (buf[0] != '0');
		mutex_unlock(&priv->ctrl_lock);
	}

	return count;
}
static struct kobj_attribute bcm477x_attr_lk_enable =
	__ATTR(lk_enable, 0660, bcm477x_sysfs_lk_enable_show, bcm477x_sysfs_lk_enable_store);

static ssize_t bcm477x_sysfs_lk_timeout_show(struct kobject *kobj,
					      struct kobj_attribute *attr,
					      char *buf)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;
	long timeout = 10;

	if (priv) {
		mutex_lock(&priv->ctrl_lock);
		timeout = priv->lk_timeout_sec;
		mutex_unlock(&priv->ctrl_lock);
	}

	return sysfs_emit(buf, "timeout for lhd killer : %ld sec\n", timeout);
}

static ssize_t bcm477x_sysfs_lk_timeout_store(struct kobject *kobj,
					       struct kobj_attribute *attr,
					       const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;
	long val;
	int ret;

	ret = kstrtol(buf, 0, &val);
	if (ret)
		return ret;
	if (val < 10)
		val = 10;

	if (priv) {
		mutex_lock(&priv->ctrl_lock);
		priv->lk_timeout_sec = val;
		mutex_unlock(&priv->ctrl_lock);
	}

	return count;
}
static struct kobj_attribute bcm477x_attr_lk_timeout =
	__ATTR(lk_timeout, 0660, bcm477x_sysfs_lk_timeout_show, bcm477x_sysfs_lk_timeout_store);

static ssize_t bcm477x_sysfs_bbd_show(struct kobject *kobj,
				      struct kobj_attribute *attr,
				      char *buf)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;
	char last_cmd[BCM477X_BBD_CTRL_LOG_LEN];
	bool esw_ready, bbd_pt, ssi_pt, gps_core, gps_sensor;

	if (!priv)
		return -ENODEV;

	mutex_lock(&priv->ctrl_lock);
	strscpy(last_cmd, priv->last_ctrl_cmd, sizeof(last_cmd));
	esw_ready = priv->esw_ready;
	bbd_pt = priv->bbd_passthru;
	ssi_pt = priv->ssi_passthru;
	gps_core = priv->gps_core_on;
	gps_sensor = priv->gps_sensor_on;
	mutex_unlock(&priv->ctrl_lock);

	return sysfs_emit(buf,
			  "esw_ready=%d bbd_passthru=%d ssi_passthru=%d gps_core_on=%d gps_sensor_on=%d ctrl_cmds=%lld esw_crashes=%lld reset_reqs=%lld last_cmd=%s\n",
			  esw_ready, bbd_pt, ssi_pt, gps_core, gps_sensor,
			  atomic64_read(&priv->ctrl_cmd_count),
			  atomic64_read(&priv->esw_crash_count),
			  atomic64_read(&priv->reset_req_count),
			  last_cmd[0] ? last_cmd : "none");
}

static ssize_t bcm477x_sysfs_bbd_store(struct kobject *kobj,
				       struct kobj_attribute *attr,
				       const char *buf, size_t count)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;

	if (!count)
		return -EINVAL;
	if (!priv)
		return -ENODEV;

	if (strstr(buf, BCM477X_BBD_CTRL_RESET_REQ)) {
		mutex_lock(&priv->ctrl_lock);
		strscpy(priv->last_ctrl_cmd, BCM477X_BBD_CTRL_RESET_REQ,
			sizeof(priv->last_ctrl_cmd));
		mutex_unlock(&priv->ctrl_lock);
		atomic64_inc(&priv->ctrl_cmd_count);
		bcm477x_bbd_request_reset(priv);
	} else {
		bcm477x_handle_bbd_control(priv, buf, count);
	}

	return count;
}
static struct kobj_attribute bcm477x_attr_bbd =
	__ATTR(bbd, 0660, bcm477x_sysfs_bbd_show, bcm477x_sysfs_bbd_store);

static ssize_t bcm477x_sysfs_pl_show(struct kobject *kobj,
				     struct kobj_attribute *attr,
				     char *buf)
{
	struct bcm477x_ssi *priv = bcm477x_primary_priv;
	struct bcm477x_tl_stats st;
	s64 ioctl_rej = 0;
	int i;

	if (!priv)
		return -ENODEV;

	mutex_lock(&priv->tl_lock);
	st = priv->tl_parser->stats;
	mutex_unlock(&priv->tl_lock);

	for (i = 0; i < BCM477X_BBD_NR_DEVS; i++)
		ioctl_rej += atomic64_read(&priv->bbd[i].ioctl_rejected);

	return sysfs_emit(buf,
			  "rx_frames=%llu rx_bad_crc=%llu rx_bad_escape=%llu rx_overflow=%llu rx_bad_len=%llu rx_reliable=%llu rx_rel_ack=%llu rx_rel_nack=%llu rx_internal=%llu rx_sensor_rpcs=%llu tx_reliable=%llu synced=%d last_rx_seq=%u last_rx_rel=%u patch_bytes_read=%lld sensor_writes_dropped=%lld reliable_writes_dropped=%lld ioctl_rejected=%lld\n",
			  st.rx_frames, st.rx_bad_crc, st.rx_bad_escape,
			  st.rx_overflow, st.rx_bad_len,
			  st.rx_reliable_frames, st.rx_reliable_acks,
			  st.rx_reliable_nacks, st.rx_internal_frames,
			  st.rx_sensor_rpcs, st.tx_reliable_frames,
			  st.synced, st.last_rx_seq, st.last_rx_rel,
			  atomic64_read(&priv->patch_bytes_read),
			  atomic64_read(&priv->sensor_writes_dropped),
			  atomic64_read(&priv->reliable_writes_dropped),
			  ioctl_rej);
}
static struct kobj_attribute bcm477x_attr_pl =
	__ATTR(pl, 0440, bcm477x_sysfs_pl_show, NULL);

static struct attribute *bcm477x_bbd_sysfs_attrs[] = {
	&bcm477x_attr_lk_enable.attr,
	&bcm477x_attr_lk_timeout.attr,
	&bcm477x_attr_bbd.attr,
	&bcm477x_attr_pl.attr,
	NULL,
};

static const struct attribute_group bcm477x_bbd_sysfs_group = {
	.attrs = bcm477x_bbd_sysfs_attrs,
};

static void bcm477x_regulator_disable(void *data)
{
	regulator_disable(data);
}

static int bcm477x_probe(struct spi_device *spi)
{
	struct bcm477x_ssi *priv;
	int ret;

	priv = devm_kzalloc(&spi->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->spi = spi;
	spi_set_drvdata(spi, priv);

	spin_lock_init(&priv->irq_lock);
	mutex_init(&priv->spi_lock);
	mutex_init(&priv->rx_lock);
	mutex_init(&priv->tl_lock);
	mutex_init(&priv->ctrl_lock);
	mutex_init(&priv->patch_lock);
	init_waitqueue_head(&priv->read_wait);
	INIT_WORK(&priv->rx_work, bcm477x_rx_work_fn);

	priv->tl_parser = devm_kzalloc(&spi->dev, sizeof(*priv->tl_parser),
				       GFP_KERNEL);
	priv->tl_tx_buf = devm_kzalloc(&spi->dev, BCM477X_TL_MAX_WIRE_FRAME,
				       GFP_KERNEL);
	if (!priv->tl_parser || !priv->tl_tx_buf)
		return -ENOMEM;
	bcm477x_tl_parser_init(priv->tl_parser);

	priv->vdd_mcu = devm_regulator_get_optional(&spi->dev, "vdd-mcu");
	if (IS_ERR(priv->vdd_mcu)) {
		ret = PTR_ERR(priv->vdd_mcu);
		if (ret != -ENODEV)
			return dev_err_probe(&spi->dev, ret,
					     "failed to get vdd-mcu supply\n");
		priv->vdd_mcu = NULL;
	} else {
		ret = regulator_enable(priv->vdd_mcu);
		if (ret)
			return dev_err_probe(&spi->dev, ret,
					     "failed to enable vdd-mcu supply\n");
		ret = devm_add_action_or_reset(&spi->dev,
					       bcm477x_regulator_disable,
					       priv->vdd_mcu);
		if (ret)
			return ret;
	}

	priv->gps_pwr_en = devm_gpiod_get(&spi->dev, "gps-pwr-en",
					  GPIOD_OUT_LOW);
	if (IS_ERR(priv->gps_pwr_en))
		return dev_err_probe(&spi->dev, PTR_ERR(priv->gps_pwr_en),
				     "failed to get gps-pwr-en gpio\n");

	priv->mcu_req = devm_gpiod_get(&spi->dev, "mcu-req", GPIOD_OUT_LOW);
	if (IS_ERR(priv->mcu_req))
		return dev_err_probe(&spi->dev, PTR_ERR(priv->mcu_req),
				     "failed to get mcu-req gpio\n");

	priv->mcu_resp = devm_gpiod_get(&spi->dev, "mcu-resp", GPIOD_IN);
	if (IS_ERR(priv->mcu_resp))
		return dev_err_probe(&spi->dev, PTR_ERR(priv->mcu_resp),
				     "failed to get mcu-resp gpio\n");

	priv->host_req = devm_gpiod_get(&spi->dev, "host-req", GPIOD_IN);
	if (IS_ERR(priv->host_req))
		return dev_err_probe(&spi->dev, PTR_ERR(priv->host_req),
				     "failed to get host-req gpio\n");

	priv->batch_wake = devm_gpiod_get_optional(&spi->dev, "batch-wake",
						   GPIOD_OUT_HIGH);
	if (IS_ERR(priv->batch_wake))
		return dev_err_probe(&spi->dev, PTR_ERR(priv->batch_wake),
				     "failed to get batch-wake gpio\n");
	if (priv->batch_wake)
		priv->batch_wake_val = 1;

	priv->shub_int = devm_gpiod_get_optional(&spi->dev, "shub-int",
						 GPIOD_IN);
	if (IS_ERR(priv->shub_int))
		return dev_err_probe(&spi->dev, PTR_ERR(priv->shub_int),
				     "failed to get shub-int gpio\n");

	spi->mode = SPI_MODE_3;
	spi->bits_per_word = 8;
	ret = spi_setup(spi);
	if (ret)
		return dev_err_probe(&spi->dev, ret, "spi_setup failed\n");

	priv->tx_buf = devm_kzalloc(&spi->dev, BCM477X_SSI_FRAME_BUF_SIZE,
				    GFP_KERNEL);
	priv->rx_buf = devm_kzalloc(&spi->dev, BCM477X_SSI_FRAME_BUF_SIZE,
				    GFP_KERNEL);
	if (!priv->tx_buf || !priv->rx_buf)
		return -ENOMEM;

	ret = kfifo_alloc(&priv->rx_fifo, BCM477X_RX_FIFO_SIZE, GFP_KERNEL);
	if (ret)
		return ret;

	priv->wq = alloc_ordered_workqueue("bcm477x_ssi",
					   WQ_MEM_RECLAIM | WQ_HIGHPRI);
	if (!priv->wq) {
		ret = -ENOMEM;
		goto err_free_fifo;
	}

	priv->host_req_irq = of_irq_get_byname(spi->dev.of_node, "host-req");
	if (priv->host_req_irq < 0)
		priv->host_req_irq = gpiod_to_irq(priv->host_req);
	if (priv->host_req_irq < 0) {
		ret = priv->host_req_irq;
		dev_err(&spi->dev, "failed to resolve host-req irq: %d\n", ret);
		goto err_destroy_wq;
	}

	ret = devm_request_irq(&spi->dev, priv->host_req_irq,
			       bcm477x_irq_handler,
			       IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN,
			       "bcm477x-host-req", priv);
	if (ret) {
		dev_err(&spi->dev, "failed to request host-req irq %d: %d\n",
			priv->host_req_irq, ret);
		goto err_destroy_wq;
	}

	priv->misc.minor = MISC_DYNAMIC_MINOR;
	priv->misc.name = "ttyBCM";
	priv->misc.fops = &bcm477x_fops;
	priv->misc.parent = &spi->dev;

	ret = misc_register(&priv->misc);
	if (ret) {
		dev_err(&spi->dev, "failed to register /dev/ttyBCM: %d\n", ret);
		goto err_destroy_wq;
	}

	priv->iio = bcm477x_iio_create(&spi->dev, bcm477x_iio_send_ssp, priv);
	if (IS_ERR(priv->iio)) {
		ret = PTR_ERR(priv->iio);
		priv->iio = NULL;
		goto err_deregister_tty;
	}

	ret = bcm477x_bbd_register_devs(priv);
	if (ret)
		goto err_destroy_iio;

	bcm477x_primary_priv = priv;
	priv->lk_enabled = false;
	priv->lk_timeout_sec = 30;

	priv->bbd_kobj = kobject_create_and_add("bbd", NULL);
	if (priv->bbd_kobj) {
		ret = sysfs_create_group(priv->bbd_kobj, &bcm477x_bbd_sysfs_group);
		if (ret) {
			dev_warn(&spi->dev, "failed to create /sys/bbd sysfs group: %d\n", ret);
			kobject_put(priv->bbd_kobj);
			priv->bbd_kobj = NULL;
		}
	} else {
		dev_warn(&spi->dev, "failed to create /sys/bbd kobject\n");
	}

	dev_info(&spi->dev,
		 "BCM477x SSI/BBD transport ready (/dev/ttyBCM + /dev/bbd_{patch,urgent_patch,control,sensor,reliable}, host-req irq %d, max %u Hz)\n",
		 priv->host_req_irq, spi->max_speed_hz);

	return 0;

err_destroy_iio:
	bcm477x_iio_destroy(priv->iio);
	priv->iio = NULL;
err_deregister_tty:
	misc_deregister(&priv->misc);
err_destroy_wq:
	destroy_workqueue(priv->wq);
err_free_fifo:
	kfifo_free(&priv->rx_fifo);
	return ret;
}

static void bcm477x_remove(struct spi_device *spi)
{
	struct bcm477x_ssi *priv = spi_get_drvdata(spi);
	unsigned long flags;

	spin_lock_irqsave(&priv->irq_lock, flags);
	priv->removing = true;
	priv->opened = false;
	bcm477x_irq_disable_locked(priv);
	spin_unlock_irqrestore(&priv->irq_lock, flags);

	wake_up_interruptible_all(&priv->read_wait);

	if (priv->bbd_kobj) {
		sysfs_remove_group(priv->bbd_kobj, &bcm477x_bbd_sysfs_group);
		kobject_put(priv->bbd_kobj);
		priv->bbd_kobj = NULL;
	}
	if (bcm477x_primary_priv == priv)
		bcm477x_primary_priv = NULL;

	bcm477x_bbd_unregister_devs(priv);
	misc_deregister(&priv->misc);

	cancel_work_sync(&priv->rx_work);
	bcm477x_iio_destroy(priv->iio);
	priv->iio = NULL;
	destroy_workqueue(priv->wq);

	gpiod_set_value_cansleep(priv->mcu_req, 0);
	gpiod_set_value_cansleep(priv->gps_pwr_en, 0);

	mutex_lock(&priv->patch_lock);
	if (priv->patch_fw) {
		release_firmware(priv->patch_fw);
		priv->patch_fw = NULL;
	}
	mutex_unlock(&priv->patch_lock);

	kfifo_free(&priv->rx_fifo);
}

static const struct of_device_id bcm477x_of_match[] = {
	{ .compatible = "brcm,bcm47752" },
	{ .compatible = "ssp,BCM4773" },
	{ }
};
MODULE_DEVICE_TABLE(of, bcm477x_of_match);

static const struct spi_device_id bcm477x_spi_ids[] = {
	{ "bcm47752", 0 },
	{ "BCM4773", 0 },
	{ }
};
MODULE_DEVICE_TABLE(spi, bcm477x_spi_ids);

static struct spi_driver bcm477x_spi_driver = {
	.driver = {
		.name = "bcm477x-ssi",
		.of_match_table = bcm477x_of_match,
		.dev_groups = bcm477x_groups,
	},
	.id_table = bcm477x_spi_ids,
	.probe = bcm477x_probe,
	.remove = bcm477x_remove,
};
module_spi_driver(bcm477x_spi_driver);

MODULE_DESCRIPTION("Broadcom BCM4773/BCM47752 SPI SSI and BBD char-device transport driver");
MODULE_AUTHOR("omnipha/linux-samsung-s10-exynos9820 contributors");
MODULE_LICENSE("GPL");
