/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * In-kernel IIO sensor bridge for the Broadcom BCM4773 / BCM47752
 * Samsung SSP SensorHub over BBD RPC 0x20 / 0x21.
 */

#ifndef _SSP_BCM477X_IIO_H_
#define _SSP_BCM477X_IIO_H_

#include <linux/types.h>

struct device;
struct bcm477x_ssp_iio;

typedef int (*bcm477x_ssp_send_fn)(void *ctx, const u8 *payload, size_t len);

struct bcm477x_ssp_iio *bcm477x_iio_create(struct device *dev,
					   bcm477x_ssp_send_fn send_fn,
					   void *ctx);
void bcm477x_iio_destroy(struct bcm477x_ssp_iio *iio);
void bcm477x_iio_on_esw_ready(struct bcm477x_ssp_iio *iio);
void bcm477x_iio_on_esw_down(struct bcm477x_ssp_iio *iio);
void bcm477x_iio_on_rpc_response(struct bcm477x_ssp_iio *iio,
				 const u8 *body, size_t len);

#endif /* _SSP_BCM477X_IIO_H_ */
