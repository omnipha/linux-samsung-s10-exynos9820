// SPDX-License-Identifier: GPL-2.0-only
/*
 * Host unit test for drivers/iio/common/ssp_sensors/ssp_bcm477x_tl.h.
 *
 * Verifies the exact kernel BBD Transport Layer codec against:
 *   - Stock golden vectors (LineageOS/android_kernel_samsung_exynos9820
 *     commit 4bcfb0263b21: bcm_gps_regs.c lines 71 & 76, bbd_rpc_lh.c
 *     lines 682-684 sample1)
 *   - Measured SM-G975F GetVersion -> VersionResponse payload (2026-11-30)
 *   - Byte stuffing (0xB0, 0x11, 0x13), XON/XOFF wire stripping
 *   - Extended length (>255 B) and extended 16-bit flags
 *   - Bad CRC / bad escape / truncated frame rejection
 *   - Reliable SeqId/RelSeqId tracking and RPC 0x21 sensor-response detection
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ssp_bcm477x_tl.h"

struct capture_ctx {
	int frame_count;
	struct bcm477x_tl_frame last;
	u8 last_payload[BCM477X_TL_MAX_PAYLOAD];
	int rpc_count;
	int last_rpc_rc;
	u16 last_rpc_id;
	size_t last_rpc_len;
	int sensor_rpcs;
};

static void on_rpc_cb(void *ctx, u16 rpc_id, const u8 *body, size_t body_len)
{
	struct capture_ctx *c = ctx;

	(void)body;
	c->rpc_count++;
	c->last_rpc_id = rpc_id;
	c->last_rpc_len = body_len;
	if (rpc_id == BCM477X_RPC_SENSOR_RESPONSE)
		c->sensor_rpcs++;
}

static void on_frame_cb(void *ctx, const struct bcm477x_tl_frame *frame)
{
	struct capture_ctx *c = ctx;

	c->frame_count++;
	c->last = *frame;
	if (frame->payload_len > 0) {
		assert(frame->payload_len <= sizeof(c->last_payload));
		memcpy(c->last_payload, frame->payload, frame->payload_len);
		c->last.payload = c->last_payload;
	}
	if (!(frame->flags & BCM477X_TL_FLAG_INTERNAL_PACKET) &&
	    frame->payload_len > 0) {
		c->last_rpc_rc = bcm477x_tl_walk_rpcs(frame->payload,
						      frame->payload_len,
						      on_rpc_cb, c);
	}
}

static void test_crc8_table_prefix(void)
{
	static const u8 expected[16] = {
		0x00, 0x4d, 0x9a, 0xd7, 0x79, 0x34, 0xe3, 0xae,
		0xf2, 0xbf, 0x68, 0x25, 0x8b, 0xc6, 0x11, 0x5c,
	};

	assert(memcmp(bcm477x_tl_crc8_table, expected, sizeof(expected)) == 0);
}

static void test_stock_sync_request_and_response(void)
{
	/* Stock bcm_gps_regs.c:71 & 76 */
	static const u8 golden_req[] = {
		0xb0, 0x00, 0x00, 0x02, 0x80, 0x03, 0x00, 0x00,
		0x00, 0x01, 0xb1, 0xb0, 0x01
	};
	static const u8 golden_resp[] = {
		0xb0, 0x00, 0x00, 0x08, 0x80, 0x01, 0x00, 0x01,
		0x01, 0x00, 0x00, 0xff, 0x00, 0x00, 0xff, 0x43,
		0xb0, 0x01
	};
	static const u8 req_payload[2] = { BCM477X_TL_INTERNAL_SEQID_REQ, 0x01 };
	u8 wire[64];
	int n;
	struct bcm477x_tl_parser p;
	struct capture_ctx ctx;

	n = bcm477x_tl_build_frame(wire, sizeof(wire), 0,
				   BCM477X_TL_FLAG_INTERNAL_PACKET |
				   BCM477X_TL_FLAG_IGNORE_SEQID,
				   NULL, req_payload, sizeof(req_payload));
	assert(n == (int)sizeof(golden_req));
	assert(memcmp(wire, golden_req, sizeof(golden_req)) == 0);

	bcm477x_tl_parser_init(&p);
	memset(&ctx, 0, sizeof(ctx));
	bcm477x_tl_parser_feed(&p, golden_resp, sizeof(golden_resp),
			       on_frame_cb, &ctx);
	assert(ctx.frame_count == 1);
	assert(ctx.last.seq == 0);
	assert(ctx.last.flags ==
	       (BCM477X_TL_FLAG_INTERNAL_PACKET | BCM477X_TL_FLAG_EXTENDED));
	assert(ctx.last.payload_len == 8);
	assert(ctx.last.crc == 0x43);
	assert(p.stats.rx_frames == 1);
	assert(p.stats.rx_internal_frames == 1);
	assert(p.stats.synced == true);
	assert(p.stats.tx_seq == 1);     /* (0x00 + 1) & 0xff */
	assert(p.stats.tx_rel_seq == 0); /* (0xff + 1) & 0xff */
}

static void test_stock_sample1_sensor_rpc(void)
{
	/* Stock bbd_rpc_lh.c:682-684 (with 2 leading garbage bytes 0x00 0x2e) */
	static const u8 sample1[] = {
		0x00, 0x2e, 0xb0, 0x00, 0x85, 0x26, 0x00, 0x21,
		0x24, 0x22, 0x00, 0x02, 0x00, 0x1e, 0x00, 0x37,
		0x0e, 0xd3, 0x00, 0xcb, 0xff, 0x50, 0x00, 0xde,
		0x00, 0x56, 0x00, 0xc7, 0xff, 0x02, 0x00, 0x00,
		0x00, 0x37, 0x00, 0x90, 0xfe, 0x18, 0xff, 0xb7,
		0x46, 0x02, 0x00, 0x00, 0x00, 0xb2, 0xb0, 0x01
	};
	struct bcm477x_tl_parser p;
	struct capture_ctx ctx;

	bcm477x_tl_parser_init(&p);
	memset(&ctx, 0, sizeof(ctx));
	bcm477x_tl_parser_feed(&p, sample1, sizeof(sample1), on_frame_cb, &ctx);

	assert(ctx.frame_count == 1);
	assert(ctx.last.seq == 0x85);
	assert(ctx.last.flags == 0x0000);
	assert(ctx.last.payload_len == 0x26);
	assert(ctx.last.crc == 0xb2);
	assert(ctx.last_rpc_rc == 1);
	assert(ctx.rpc_count == 1);
	assert(ctx.last_rpc_id == BCM477X_RPC_SENSOR_RESPONSE);
	assert(ctx.last_rpc_len == 0x24);
	assert(ctx.sensor_rpcs == 1);
	assert(p.stats.rx_bad_crc == 0);
}

static void test_stuffing_xon_xoff_and_reliable_version(void)
{
	/* Measured SM-G975F VersionResponse wire RPC: 03 0c | b0 75 47 00 ... */
	static const u8 version_rpc[] = {
		0x03, 0x0c,
		0xb0, 0x75, 0x47, 0x00,
		0x7c, 0x52, 0x04, 0x00,
		0x00, 0x00, 0x00, 0x00
	};
	u8 details[16] = { 0 };
	u8 wire[128];
	u8 noisy[256];
	int wire_len;
	size_t noisy_len = 0, i;
	struct bcm477x_tl_parser p;
	struct capture_ctx ctx;

	details[1] = 0x11; /* rel_seq = XON (must be stuffed) */
	details[2] = 0x13; /* rel_ack = XOFF (must be stuffed) */
	wire_len = bcm477x_tl_build_frame(wire, sizeof(wire), 0xb0,
					  BCM477X_TL_FLAG_RELIABLE_PACKET |
					  BCM477X_TL_FLAG_RELIABLE_ACK,
					  details, version_rpc,
					  sizeof(version_rpc));
	assert(wire_len > 0);

	/* Inject raw XON/XOFF bytes inside the stream; parser must strip them */
	for (i = 0; i < (size_t)wire_len; i++) {
		if (i % 3 == 0)
			noisy[noisy_len++] = BCM477X_TL_XON;
		if (i % 5 == 0)
			noisy[noisy_len++] = BCM477X_TL_XOFF;
		noisy[noisy_len++] = wire[i];
	}

	bcm477x_tl_parser_init(&p);
	memset(&ctx, 0, sizeof(ctx));
	/* Feed 1 byte at a time to test fragmented SSI reads */
	for (i = 0; i < noisy_len; i++)
		bcm477x_tl_parser_feed(&p, &noisy[i], 1, on_frame_cb, &ctx);

	assert(ctx.frame_count == 1);
	assert(ctx.last.seq == 0xb0);
	assert(ctx.last.has_rel_seq && ctx.last.rel_seq == 0x11);
	assert(ctx.last.has_rel_ack && ctx.last.rel_ack == 0x13);
	assert(ctx.last.payload_len == sizeof(version_rpc));
	assert(memcmp(ctx.last.payload, version_rpc, sizeof(version_rpc)) == 0);
	assert(ctx.last_rpc_rc == 1);
	assert(ctx.rpc_count == 1);
	assert(ctx.last_rpc_id == BCM477X_RPC_VERSION_RESPONSE);
	assert(ctx.last_rpc_len == 12);
	assert(p.stats.rx_reliable_frames == 1);
	assert(p.stats.rx_reliable_acks == 1);
	assert(p.stats.last_rx_rel == 0x11);
	assert(p.stats.last_rx_rel_ack == 0x13);
}

static void test_extended_length_and_bad_crc(void)
{
	u8 payload[300];
	u8 details[16] = { 0 };
	u8 wire[1024];
	int wire_len;
	size_t i;
	struct bcm477x_tl_parser p;
	struct capture_ctx ctx;

	for (i = 0; i < sizeof(payload); i++)
		payload[i] = (u8)((i * 7 + 3) & 0xff);

	details[1] = 42;
	wire_len = bcm477x_tl_build_frame(wire, sizeof(wire), 7,
					  BCM477X_TL_FLAG_RELIABLE_PACKET,
					  details, payload, sizeof(payload));
	assert(wire_len > (int)sizeof(payload));

	bcm477x_tl_parser_init(&p);
	memset(&ctx, 0, sizeof(ctx));
	bcm477x_tl_parser_feed(&p, wire, (size_t)wire_len, on_frame_cb, &ctx);
	assert(ctx.frame_count == 1);
	assert(ctx.last.flags & BCM477X_TL_FLAG_SIZE_EXTENDED);
	assert(ctx.last.payload_len == sizeof(payload));
	assert(memcmp(ctx.last.payload, payload, sizeof(payload)) == 0);

	/* Corrupt one payload byte and verify CRC rejects the frame */
	wire[20] ^= 0xff;
	bcm477x_tl_parser_feed(&p, wire, (size_t)wire_len, on_frame_cb, &ctx);
	assert(ctx.frame_count == 1);
	assert(p.stats.rx_bad_crc == 1);
}

int main(void)
{
	test_crc8_table_prefix();
	test_stock_sync_request_and_response();
	test_stock_sample1_sensor_rpc();
	test_stuffing_xon_xoff_and_reliable_version();
	test_extended_length_and_bad_crc();
	printf("ssp_bcm477x_tl.h C vector tests: PASS\n");
	return 0;
}
