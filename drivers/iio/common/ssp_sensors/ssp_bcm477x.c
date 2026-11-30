// SPDX-License-Identifier: GPL-2.0-only
/*
 * Broadcom BCM4773 / BCM47752 SPI SSI transport driver
 *
 * Exposes the Broadcom SPI Streaming Interface (SSI) byte stream used by
 * Samsung Exynos 9820 (Galaxy S10 / S10+) devices as /dev/ttyBCM along with
 * sysfs controls for the standby power-enable (gps-pwr-en / nStandby) and
 * handshake GPIOs. This transport is shared between the sensor hub (SSP over
 * BBD/RPC) and the GNSS location daemon (lhd/gpsd).
 *
 * Protocol constants and handshake sequencing are based on the GPL-2.0
 * Samsung/Broadcom BBD SPI driver (drivers/sensorhub/brcm/bbdpl/bcm_gps_spi.c)
 * and the SM-G975F wake-source fix from Artur Szafraniec
 * (gangg111/S10Plus_Linux patch 0025: do not arm host_req as a system wakeup
 * source because the hub asserts it ~6 times/sec while GNSS is active).
 */

#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/device.h>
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
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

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
#define BCM477X_HELLO_TIMEOUT_MS	100
#define BCM477X_HELLO_PULSE_MS		20
#define BCM477X_TX_FC_RETRIES		8
#define BCM477X_RX_DRAIN_LIMIT		32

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
};

static inline struct bcm477x_ssi *misc_to_bcm(struct file *filp)
{
	return container_of(filp->private_data, struct bcm477x_ssi, misc);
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

	mutex_lock(&priv->rx_lock);
	free_space = kfifo_avail(&priv->rx_fifo);
	mutex_unlock(&priv->rx_lock);

	if (!free_space)
		return -ENOSPC;

	read_len = min(avail, (size_t)BCM477X_SSI_MAX_PAYLOAD);
	read_len = min(read_len, free_space);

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

	if (got) {
		mutex_lock(&priv->rx_lock);
		kfifo_in(&priv->rx_fifo, &priv->rx_buf[BCM477X_SSI_HDR_LEN],
			 got);
		mutex_unlock(&priv->rx_lock);
		wake_up_interruptible(&priv->read_wait);
	}

	return got;
}

static void bcm477x_drain_rx_locked(struct bcm477x_ssi *priv)
{
	int loops, ret;

	for (loops = 0; loops < BCM477X_RX_DRAIN_LIMIT; loops++) {
		if (!priv->opened || priv->removing)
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
		size_t accepted;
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

static struct attribute *bcm477x_attrs[] = {
	&dev_attr_gps_pwr_en.attr,
	&dev_attr_mcu_req.attr,
	&dev_attr_mcu_resp.attr,
	&dev_attr_host_req.attr,
	&dev_attr_shub_int.attr,
	&dev_attr_batch_wake.attr,
	&dev_attr_irq_count.attr,
	NULL,
};
ATTRIBUTE_GROUPS(bcm477x);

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
	init_waitqueue_head(&priv->read_wait);
	INIT_WORK(&priv->rx_work, bcm477x_rx_work_fn);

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

	dev_info(&spi->dev,
		 "BCM477x SSI transport ready (/dev/ttyBCM, host-req irq %d, max %u Hz)\n",
		 priv->host_req_irq, spi->max_speed_hz);

	return 0;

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
	misc_deregister(&priv->misc);

	cancel_work_sync(&priv->rx_work);
	destroy_workqueue(priv->wq);

	gpiod_set_value_cansleep(priv->mcu_req, 0);
	gpiod_set_value_cansleep(priv->gps_pwr_en, 0);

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

MODULE_DESCRIPTION("Broadcom BCM4773/BCM47752 SPI SSI transport driver");
MODULE_AUTHOR("omnipha/linux-samsung-s10-exynos9820 contributors");
MODULE_LICENSE("GPL");
