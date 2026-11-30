/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Broadcom BCM4773 / BCM47752 BBD Transport Layer (TL) framing codec
 *
 * Implements the Broadcom BBD wire framing documented in
 * Documentation/beyond2lte/gnss-bcm4773.md and verified against:
 *   - Stock vendor kernel (LineageOS/android_kernel_samsung_exynos9820
 *     commit 4bcfb0263b21: drivers/sensorhub/brcm/bbdpl/bbd_rpc_lh.c,
 *     bcm_gps_regs.c)
 *   - Measured live SM-G975F BCM47752 ROM traffic (GetVersion 0x00 ->
 *     VersionResponse 0x03, 2026-11-30)
 *
 * Kept self-contained so the exact kernel codec can also be compiled and
 * verified in host unit tests (tools/s10-gnss/).
 */

#ifndef _SSP_BCM477X_TL_H_
#define _SSP_BCM477X_TL_H_

#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/types.h>
#else
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#ifndef BIT
#define BIT(nr) (1U << (nr))
#endif
#endif

/* Software flow-control bytes ignored when unescaped on the wire */
#define BCM477X_TL_XON			0x11
#define BCM477X_TL_XOFF			0x13

/* Frame delimiters and byte-stuffing markers (Stock: bbd_rpc_lh.c:98-109) */
#define BCM477X_TL_ESC			0xB0
#define BCM477X_TL_SOP			0x00
#define BCM477X_TL_EOP			0x01
#define BCM477X_TL_ESC_ESC		0x03
#define BCM477X_TL_ESC_XON		0x04
#define BCM477X_TL_ESC_XOFF		0x05

/* 16-bit Transport Layer flag bitmask (Stock: bbd_rpc_lh.c:114-132) */
#define BCM477X_TL_FLAG_PACKET_ACK	BIT(0)	/* 0x0001: acked SeqId */
#define BCM477X_TL_FLAG_RELIABLE_PACKET	BIT(1)	/* 0x0002: reliable SeqId */
#define BCM477X_TL_FLAG_RELIABLE_ACK	BIT(2)	/* 0x0004: acked rel SeqId */
#define BCM477X_TL_FLAG_RELIABLE_NACK	BIT(3)	/* 0x0008: last valid rel SeqId */
#define BCM477X_TL_FLAG_MSG_LOST	BIT(4)	/* 0x0010: remote lost count */
#define BCM477X_TL_FLAG_MSG_GARBAGE	BIT(5)	/* 0x0020: remote garbage count */
#define BCM477X_TL_FLAG_SIZE_EXTENDED	BIT(6)	/* 0x0040: payload size MSB */
#define BCM477X_TL_FLAG_EXTENDED	BIT(7)	/* 0x0080: flags MSB */
#define BCM477X_TL_FLAG_INTERNAL_PACKET	BIT(8)	/* 0x0100: internal TL message */
#define BCM477X_TL_FLAG_IGNORE_SEQID	BIT(9)	/* 0x0200: ignore SeqId jump */
#define BCM477X_TL_KNOWN_FLAGS_MASK	0x03FFU

/* Internal TL message types (Stock: bcm_gps_regs.c:71,76) */
#define BCM477X_TL_INTERNAL_SEQID_REQ	0x00
#define BCM477X_TL_INTERNAL_SEQID_RESP	0x01

/* RPC IDs (Stock: bbd_rpc_lh.c:137-172) */
#define BCM477X_RPC_GET_VERSION		0x00
#define BCM477X_RPC_VERSION_RESPONSE	0x03
#define BCM477X_RPC_SENSOR_REQUEST	0x20
#define BCM477X_RPC_SENSOR_RESPONSE	0x21

#define BCM477X_TL_MAX_PAYLOAD		2048
#define BCM477X_TL_MAX_HEADER		20
#define BCM477X_TL_MAX_FRAME		(BCM477X_TL_MAX_PAYLOAD + \
					 BCM477X_TL_MAX_HEADER)
/* Worst-case stuffed wire size: 2 (SOP) + 2*MAX_FRAME + 2 (EOP) */
#define BCM477X_TL_MAX_WIRE_FRAME	(4 + 2 * BCM477X_TL_MAX_FRAME)

struct bcm477x_tl_frame {
	u8 seq;
	u16 flags;
	u16 payload_len;
	const u8 *payload;
	u8 crc;

	bool has_pkt_ack;
	u8 pkt_ack;
	bool has_rel_seq;
	u8 rel_seq;
	bool has_rel_ack;
	u8 rel_ack;
	bool has_rel_nack;
	u8 rel_nack;
};

struct bcm477x_tl_stats {
	u64 rx_frames;
	u64 rx_bad_crc;
	u64 rx_bad_escape;
	u64 rx_overflow;
	u64 rx_bad_len;
	u64 rx_reliable_frames;
	u64 rx_reliable_acks;
	u64 rx_reliable_nacks;
	u64 rx_internal_frames;
	u64 rx_sensor_rpcs;
	u64 tx_reliable_frames;

	u8 last_rx_seq;
	u8 last_rx_rel;
	u8 last_rx_rel_ack;
	u8 tx_seq;
	u8 tx_rel_seq;
	bool synced;
};

struct bcm477x_tl_parser {
	bool in_frame;
	bool escaped;
	size_t len;
	u8 buf[BCM477X_TL_MAX_FRAME];
	struct bcm477x_tl_stats stats;
};

typedef void (*bcm477x_tl_frame_cb)(void *ctx,
				    const struct bcm477x_tl_frame *frame);
typedef void (*bcm477x_tl_rpc_cb)(void *ctx, u16 rpc_id,
				  const u8 *body, size_t body_len);

/*
 * Broadcom BBD CRC-8 lookup table: polynomial 0x4D, MSB-first, init 0x00.
 * Matches Stock bbd_rpc_lh.c crc_table[] byte-for-byte.
 */
static const u8 bcm477x_tl_crc8_table[256] = {
	0x00, 0x4d, 0x9a, 0xd7, 0x79, 0x34, 0xe3, 0xae,
	0xf2, 0xbf, 0x68, 0x25, 0x8b, 0xc6, 0x11, 0x5c,
	0xa9, 0xe4, 0x33, 0x7e, 0xd0, 0x9d, 0x4a, 0x07,
	0x5b, 0x16, 0xc1, 0x8c, 0x22, 0x6f, 0xb8, 0xf5,
	0x1f, 0x52, 0x85, 0xc8, 0x66, 0x2b, 0xfc, 0xb1,
	0xed, 0xa0, 0x77, 0x3a, 0x94, 0xd9, 0x0e, 0x43,
	0xb6, 0xfb, 0x2c, 0x61, 0xcf, 0x82, 0x55, 0x18,
	0x44, 0x09, 0xde, 0x93, 0x3d, 0x70, 0xa7, 0xea,
	0x3e, 0x73, 0xa4, 0xe9, 0x47, 0x0a, 0xdd, 0x90,
	0xcc, 0x81, 0x56, 0x1b, 0xb5, 0xf8, 0x2f, 0x62,
	0x97, 0xda, 0x0d, 0x40, 0xee, 0xa3, 0x74, 0x39,
	0x65, 0x28, 0xff, 0xb2, 0x1c, 0x51, 0x86, 0xcb,
	0x21, 0x6c, 0xbb, 0xf6, 0x58, 0x15, 0xc2, 0x8f,
	0xd3, 0x9e, 0x49, 0x04, 0xaa, 0xe7, 0x30, 0x7d,
	0x88, 0xc5, 0x12, 0x5f, 0xf1, 0xbc, 0x6b, 0x26,
	0x7a, 0x37, 0xe0, 0xad, 0x03, 0x4e, 0x99, 0xd4,
	0x7c, 0x31, 0xe6, 0xab, 0x05, 0x48, 0x9f, 0xd2,
	0x8e, 0xc3, 0x14, 0x59, 0xf7, 0xba, 0x6d, 0x20,
	0xd5, 0x98, 0x4f, 0x02, 0xac, 0xe1, 0x36, 0x7b,
	0x27, 0x6a, 0xbd, 0xf0, 0x5e, 0x13, 0xc4, 0x89,
	0x63, 0x2e, 0xf9, 0xb4, 0x1a, 0x57, 0x80, 0xcd,
	0x91, 0xdc, 0x0b, 0x46, 0xe8, 0xa5, 0x72, 0x3f,
	0xca, 0x87, 0x50, 0x1d, 0xb3, 0xfe, 0x29, 0x64,
	0x38, 0x75, 0xa2, 0xef, 0x41, 0x0c, 0xdb, 0x96,
	0x42, 0x0f, 0xd8, 0x95, 0x3b, 0x76, 0xa1, 0xec,
	0xb0, 0xfd, 0x2a, 0x67, 0xc9, 0x84, 0x53, 0x1e,
	0xeb, 0xa6, 0x71, 0x3c, 0x92, 0xdf, 0x08, 0x45,
	0x19, 0x54, 0x83, 0xce, 0x60, 0x2d, 0xfa, 0xb7,
	0x5d, 0x10, 0xc7, 0x8a, 0x24, 0x69, 0xbe, 0xf3,
	0xaf, 0xe2, 0x35, 0x78, 0xd6, 0x9b, 0x4c, 0x01,
	0xf4, 0xb9, 0x6e, 0x23, 0x8d, 0xc0, 0x17, 0x5a,
	0x06, 0x4b, 0x9c, 0xd1, 0x7f, 0x32, 0xe5, 0xa8,
};

static inline u8 bcm477x_tl_crc8(const u8 *data, size_t len)
{
	u8 crc = 0;
	size_t i;

	for (i = 0; i < len; i++)
		crc = bcm477x_tl_crc8_table[crc ^ data[i]];

	return (u8)(((crc & 0x0fU) << 4) | ((crc & 0xf0U) >> 4));
}

static inline void bcm477x_tl_parser_init(struct bcm477x_tl_parser *p)
{
	memset(p, 0, sizeof(*p));
}

static inline void bcm477x_tl_parser_reset_stream(struct bcm477x_tl_parser *p)
{
	p->in_frame = false;
	p->escaped = false;
	p->len = 0;
}

static inline int bcm477x_tl_decode_frame(const u8 *unstuffed, size_t len,
					  struct bcm477x_tl_frame *out,
					  struct bcm477x_tl_stats *stats)
{
	u16 payload_len, rem_flags, all_flags;
	size_t pos, rem_bytes;
	u8 expected_crc, actual_crc;
	int bit;

	if (len < 4) {
		if (stats)
			stats->rx_bad_len++;
		return -EINVAL;
	}

	expected_crc = bcm477x_tl_crc8(unstuffed + 1, len - 2);
	actual_crc = unstuffed[len - 1];
	if (expected_crc != actual_crc) {
		if (stats)
			stats->rx_bad_crc++;
		return -EBADMSG;
	}

	memset(out, 0, sizeof(*out));
	out->seq = unstuffed[0];
	out->crc = actual_crc;
	payload_len = unstuffed[1];
	rem_flags = unstuffed[2];
	all_flags = rem_flags;
	pos = 3;
	rem_bytes = len - 4;

	for (bit = 0; bit < 16 && rem_flags != 0; bit++) {
		u16 mask = (u16)(1U << bit);
		u8 val;

		if (!(rem_flags & mask))
			continue;
		if (rem_bytes == 0) {
			if (stats)
				stats->rx_bad_len++;
			return -EINVAL;
		}
		rem_flags &= ~mask;
		val = unstuffed[pos++];
		rem_bytes--;

		switch (mask) {
		case BCM477X_TL_FLAG_PACKET_ACK:
			out->has_pkt_ack = true;
			out->pkt_ack = val;
			break;
		case BCM477X_TL_FLAG_RELIABLE_PACKET:
			out->has_rel_seq = true;
			out->rel_seq = val;
			break;
		case BCM477X_TL_FLAG_RELIABLE_ACK:
			out->has_rel_ack = true;
			out->rel_ack = val;
			break;
		case BCM477X_TL_FLAG_RELIABLE_NACK:
			out->has_rel_nack = true;
			out->rel_nack = val;
			break;
		case BCM477X_TL_FLAG_SIZE_EXTENDED:
			payload_len |= (u16)val << 8;
			break;
		case BCM477X_TL_FLAG_EXTENDED:
			rem_flags |= (u16)val << 8;
			all_flags |= (u16)val << 8;
			break;
		default:
			break;
		}
	}

	if (rem_flags != 0 || payload_len != rem_bytes) {
		if (stats)
			stats->rx_bad_len++;
		return -EINVAL;
	}

	out->flags = all_flags;
	out->payload_len = payload_len;
	out->payload = unstuffed + pos;

	if (stats) {
		stats->rx_frames++;
		stats->last_rx_seq = out->seq;
		if (out->has_rel_seq) {
			stats->rx_reliable_frames++;
			stats->last_rx_rel = out->rel_seq;
		}
		if (out->has_rel_ack) {
			stats->rx_reliable_acks++;
			stats->last_rx_rel_ack = out->rel_ack;
		}
		if (out->has_rel_nack)
			stats->rx_reliable_nacks++;
		if (out->flags & BCM477X_TL_FLAG_INTERNAL_PACKET) {
			stats->rx_internal_frames++;
			if (out->payload_len >= 8 &&
			    out->payload[0] == BCM477X_TL_INTERNAL_SEQID_RESP) {
				stats->tx_seq = (u8)(out->payload[2] + 1);
				stats->tx_rel_seq = (u8)(out->payload[4] + 1);
				stats->synced = true;
			}
		}
	}

	return 0;
}

static inline int bcm477x_tl_walk_rpcs(const u8 *payload, size_t payload_len,
				       bcm477x_tl_rpc_cb on_rpc, void *ctx)
{
	size_t pos = 0;
	int count = 0;

	while (pos < payload_len) {
		u16 rpc_id, rpc_len;

		rpc_id = payload[pos++];
		if (rpc_id & 0x80U) {
			if (pos >= payload_len)
				return -EINVAL;
			rpc_id = (u16)(((rpc_id & 0x7fU) << 8) |
				       payload[pos++]);
		}

		if (pos >= payload_len)
			return -EINVAL;

		rpc_len = payload[pos++];
		if (rpc_len & 0x80U) {
			if (pos >= payload_len)
				return -EINVAL;
			rpc_len = (u16)(((rpc_len & 0x7fU) << 8) |
					payload[pos++]);
		}

		if (pos + rpc_len > payload_len)
			return -EINVAL;

		if (on_rpc)
			on_rpc(ctx, rpc_id, payload + pos, rpc_len);

		pos += rpc_len;
		count++;
	}

	return count;
}

static inline void bcm477x_tl_parser_feed(struct bcm477x_tl_parser *p,
					  const u8 *data, size_t len,
					  bcm477x_tl_frame_cb on_frame,
					  void *ctx)
{
	size_t i;

	for (i = 0; i < len; i++) {
		u8 b = data[i];

		/* Raw XON/XOFF bytes are ignored anywhere on the wire */
		if (b == BCM477X_TL_XON || b == BCM477X_TL_XOFF)
			continue;

		if (p->escaped) {
			u8 unstuffed;

			p->escaped = false;
			switch (b) {
			case BCM477X_TL_SOP:
				p->in_frame = true;
				p->len = 0;
				continue;
			case BCM477X_TL_EOP:
				if (p->in_frame) {
					struct bcm477x_tl_frame frame;

					p->in_frame = false;
					if (bcm477x_tl_decode_frame(p->buf,
								    p->len,
								    &frame,
								    &p->stats) == 0 &&
					    on_frame)
						on_frame(ctx, &frame);
				}
				p->len = 0;
				continue;
			case BCM477X_TL_ESC_ESC:
				unstuffed = BCM477X_TL_ESC;
				break;
			case BCM477X_TL_ESC_XON:
				unstuffed = BCM477X_TL_XON;
				break;
			case BCM477X_TL_ESC_XOFF:
				unstuffed = BCM477X_TL_XOFF;
				break;
			default:
				if (p->in_frame)
					p->stats.rx_bad_escape++;
				p->in_frame = false;
				p->len = 0;
				continue;
			}

			if (!p->in_frame)
				continue;
			if (p->len >= sizeof(p->buf)) {
				p->stats.rx_overflow++;
				p->in_frame = false;
				p->len = 0;
				continue;
			}
			p->buf[p->len++] = unstuffed;
			continue;
		}

		if (b == BCM477X_TL_ESC) {
			p->escaped = true;
			continue;
		}

		if (!p->in_frame)
			continue;

		if (p->len >= sizeof(p->buf)) {
			p->stats.rx_overflow++;
			p->in_frame = false;
			p->len = 0;
			continue;
		}
		p->buf[p->len++] = b;
	}
}

static inline int bcm477x_tl_emit_stuffed(u8 *out, size_t out_cap,
					  size_t *pos, u8 byte)
{
	if (byte == BCM477X_TL_ESC || byte == BCM477X_TL_XON ||
	    byte == BCM477X_TL_XOFF) {
		if (*pos + 2 > out_cap)
			return -ENOSPC;
		out[(*pos)++] = BCM477X_TL_ESC;
		if (byte == BCM477X_TL_ESC)
			out[(*pos)++] = BCM477X_TL_ESC_ESC;
		else if (byte == BCM477X_TL_XON)
			out[(*pos)++] = BCM477X_TL_ESC_XON;
		else
			out[(*pos)++] = BCM477X_TL_ESC_XOFF;
		return 0;
	}

	if (*pos + 1 > out_cap)
		return -ENOSPC;
	out[(*pos)++] = byte;
	return 0;
}

/*
 * Encode and byte-stuff a BBD Transport Layer wire frame (B0 00 ... B0 01).
 * @details_by_bit: optional 16-entry array indexed by flag bit (0..15).
 * Returns encoded byte length on success, or negative errno on failure.
 */
static inline int bcm477x_tl_build_frame(u8 *out, size_t out_cap,
					 u8 seq, u16 flags,
					 const u8 *details_by_bit,
					 const u8 *payload, size_t payload_len)
{
	u16 wire_flags;
	u8 hdr[2 + 16];
	size_t hdr_len = 0;
	size_t pos = 0;
	size_t i;
	u8 crc = 0;
	int bit, ret;

	if (payload_len > BCM477X_TL_MAX_PAYLOAD)
		return -EINVAL;
	if (payload_len && !payload)
		return -EINVAL;

	wire_flags = flags & ~(BCM477X_TL_FLAG_SIZE_EXTENDED |
			       BCM477X_TL_FLAG_EXTENDED);
	if (wire_flags & ~BCM477X_TL_KNOWN_FLAGS_MASK)
		return -EINVAL;

	if (payload_len > 0xffU)
		wire_flags |= BCM477X_TL_FLAG_SIZE_EXTENDED;
	if (wire_flags > 0xffU)
		wire_flags |= BCM477X_TL_FLAG_EXTENDED;

	hdr[hdr_len++] = (u8)(payload_len & 0xffU);
	hdr[hdr_len++] = (u8)(wire_flags & 0xffU);

	for (bit = 0; bit < 16; bit++) {
		u16 mask = (u16)(1U << bit);

		if (!(wire_flags & mask))
			continue;
		if (mask == BCM477X_TL_FLAG_SIZE_EXTENDED)
			hdr[hdr_len++] = (u8)((payload_len >> 8) & 0xffU);
		else if (mask == BCM477X_TL_FLAG_EXTENDED)
			hdr[hdr_len++] = (u8)((wire_flags >> 8) & 0xffU);
		else
			hdr[hdr_len++] = details_by_bit ? details_by_bit[bit] : 0;
	}

	/* CRC-8 over [SizeLow..end of Payload], excluding SeqId */
	for (i = 0; i < hdr_len; i++)
		crc = bcm477x_tl_crc8_table[crc ^ hdr[i]];
	for (i = 0; i < payload_len; i++)
		crc = bcm477x_tl_crc8_table[crc ^ payload[i]];
	crc = (u8)(((crc & 0x0fU) << 4) | ((crc & 0xf0U) >> 4));

	if (out_cap < 4)
		return -ENOSPC;
	out[pos++] = BCM477X_TL_ESC;
	out[pos++] = BCM477X_TL_SOP;

	ret = bcm477x_tl_emit_stuffed(out, out_cap, &pos, seq);
	if (ret)
		return ret;
	for (i = 0; i < hdr_len; i++) {
		ret = bcm477x_tl_emit_stuffed(out, out_cap, &pos, hdr[i]);
		if (ret)
			return ret;
	}
	for (i = 0; i < payload_len; i++) {
		ret = bcm477x_tl_emit_stuffed(out, out_cap, &pos, payload[i]);
		if (ret)
			return ret;
	}
	ret = bcm477x_tl_emit_stuffed(out, out_cap, &pos, crc);
	if (ret)
		return ret;

	if (pos + 2 > out_cap)
		return -ENOSPC;
	out[pos++] = BCM477X_TL_ESC;
	out[pos++] = BCM477X_TL_EOP;

	return (int)pos;
}

#endif /* _SSP_BCM477X_TL_H_ */
