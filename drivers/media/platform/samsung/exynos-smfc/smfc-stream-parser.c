// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2015 Samsung Electronics Co., Ltd.
 *		http://www.samsung.com
 *
 * JPEG stream header parser for Samsung Exynos SMFC Driver.
 * Ported from LineageOS/android_kernel_samsung_exynos9820 (lineage-20)
 * and adapted to use vb2_plane_vaddr() for MMAP/USERPTR/DMABUF buffers.
 */

#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/unaligned.h>

#include <media/videobuf2-core.h>

#include "smfc.h"

static bool smfc_alloc_tables(struct smfc_ctx *ctx)
{
	int i;

	if (!ctx->quantizer_tables) {
		ctx->quantizer_tables = kmalloc(sizeof(*ctx->quantizer_tables),
						GFP_KERNEL);
		if (!ctx->quantizer_tables)
			return false;
	}
	memset(ctx->quantizer_tables, 0, sizeof(*ctx->quantizer_tables));
	for (i = 0; i < SMFC_MAX_QTBL_COUNT; i++)
		ctx->quantizer_tables->compsel[i] = INVALID_QTBLIDX;

	if (!ctx->huffman_tables) {
		ctx->huffman_tables = kmalloc(sizeof(*ctx->huffman_tables),
					      GFP_KERNEL);
		if (!ctx->huffman_tables)
			return false;
	}
	memset(ctx->huffman_tables, 0, sizeof(*ctx->huffman_tables));

	return true;
}

static unsigned int smfc_get_num_huffval(const u8 *hufflen)
{
	unsigned int num = 0;
	int i;

	for (i = 0; i < SMFC_NUM_HCODE; i++)
		num += hufflen[i];

	return num;
}

static int smfc_parse_dht(struct smfc_ctx *ctx, const u8 **cursor,
			  const u8 *streamend)
{
	const u8 *p = *cursor;
	const u8 *segend;
	u16 len;

	if (p + 2 > streamend)
		return -EINVAL;

	len = get_unaligned_be16(p);
	if (len < 2 || p + len > streamend) {
		dev_err(ctx->smfc->dev, "Invalid DHT length %u\n", len);
		return -EINVAL;
	}

	segend = p + len;
	p += 2;

	while (p + 17 <= segend) {
		u8 tcth = *p++;
		bool dc = ((tcth >> 4) & 0xF) == 0;
		u8 idx = tcth & 0xF;
		u8 *table;
		unsigned int num_values;

		if (((tcth >> 4) & 0xF) > 1 || idx > 1) {
			dev_err(ctx->smfc->dev,
				"Unsupported TcTh %#x in DHT\n", tcth);
			return -EINVAL;
		}

		table = dc ? ctx->huffman_tables->dc[idx].code
			   : ctx->huffman_tables->ac[idx].code;
		memcpy(table, p, SMFC_NUM_HCODE);
		p += SMFC_NUM_HCODE;

		num_values = smfc_get_num_huffval(table);
		if ((dc && num_values > SMFC_NUM_DC_HVAL) ||
		    (!dc && num_values > SMFC_NUM_AC_HVAL)) {
			dev_err(ctx->smfc->dev,
				"Too many values %u in Huffman table %u,%u\n",
				num_values, tcth >> 4, idx);
			return -EINVAL;
		}

		if (p + num_values > segend) {
			dev_err(ctx->smfc->dev, "Truncated DHT values\n");
			return -EINVAL;
		}

		table = dc ? ctx->huffman_tables->dc[idx].value
			   : ctx->huffman_tables->ac[idx].value;
		memcpy(table, p, num_values);
		p += num_values;
	}

	if (p != segend) {
		dev_err(ctx->smfc->dev, "Incorrect DHT segment length %u\n", len);
		return -EINVAL;
	}

	*cursor = segend;
	return 0;
}

static int smfc_parse_dqt(struct smfc_ctx *ctx, const u8 **cursor,
			  const u8 *streamend)
{
	const u8 *p = *cursor;
	const u8 *segend;
	u16 len;

	if (p + 2 > streamend)
		return -EINVAL;

	len = get_unaligned_be16(p);
	if (len < 2 || p + len > streamend) {
		dev_err(ctx->smfc->dev, "Invalid DQT length %u\n", len);
		return -EINVAL;
	}

	segend = p + len;
	p += 2;

	while (p < segend) {
		u8 pqtq = *p++;

		if (pqtq >= SMFC_MAX_QTBL_COUNT) {
			dev_err(ctx->smfc->dev,
				"Invalid PqTq %02x in DQT\n", pqtq);
			return -EINVAL;
		}

		if (p + SMFC_MCU_SIZE > segend) {
			dev_err(ctx->smfc->dev, "Truncated DQT table\n");
			return -EINVAL;
		}

		memcpy(ctx->quantizer_tables->table[pqtq], p, SMFC_MCU_SIZE);
		p += SMFC_MCU_SIZE;
	}

	*cursor = segend;
	return 0;
}

static int smfc_parse_frameheader(struct smfc_ctx *ctx, const u8 **cursor,
				  const u8 *streamend)
{
	const u8 *p = *cursor;
	u16 len;
	u8 precision, nf;
	int i;

	if (p + 8 > streamend)
		return -EINVAL;

	len = get_unaligned_be16(p);
	if (len < 8 || p + len > streamend) {
		dev_err(ctx->smfc->dev, "Invalid SOF0 length %u\n", len);
		return -EINVAL;
	}

	precision = p[2];
	if (precision != 8) {
		dev_err(ctx->smfc->dev,
			"Unsupported bits per sample %u\n", precision);
		return -EINVAL;
	}

	ctx->stream_height = get_unaligned_be16(p + 3);
	ctx->stream_width = get_unaligned_be16(p + 5);
	nf = p[7];

	if ((nf != 3 && nf != 1) || len != 8 + 3 * nf) {
		dev_err(ctx->smfc->dev,
			"Unsupported SOF0 component count %u (len %u)\n",
			nf, len);
		return -EINVAL;
	}

	if (ctx->num_components != 0 && ctx->num_components != nf) {
		dev_err(ctx->smfc->dev,
			"Component count differs in Ns(%u) and Nf(%u)\n",
			ctx->num_components, nf);
		return -EINVAL;
	}

	ctx->num_components = nf;
	p += 8;

	for (i = 0; i < nf; i++, p += 3) {
		u8 comp_id = p[0];
		u8 h = (p[1] >> 4) & 0xF;
		u8 v = p[1] & 0xF;
		u8 tq = p[2];

		if (comp_id < 1 || comp_id > 4 || tq >= SMFC_MAX_QTBL_COUNT ||
		    h > 4 || v > 4) {
			dev_err(ctx->smfc->dev,
				"Invalid component in SOF0 %02x%02x%02x\n",
				p[0], p[1], p[2]);
			return -EINVAL;
		}

		if (comp_id == 1) {
			ctx->stream_hfactor = h;
			ctx->stream_vfactor = v;
		} else if (h != 1 || v != 1) {
			dev_err(ctx->smfc->dev,
				"Unsupported chroma factor %ux%u\n", h, v);
			return -EINVAL;
		}

		ctx->quantizer_tables->compsel[comp_id - 1] = tq;
	}

	*cursor += len;
	return 0;
}

static int smfc_parse_scanheader(struct smfc_ctx *ctx, const u8 *streambase,
				 const u8 **cursor, const u8 *streamend)
{
	const u8 *p = *cursor;
	u16 len;
	u8 ns;
	int i;

	if (p + 3 > streamend)
		return -EINVAL;

	ctx->offset_of_sos = (unsigned int)(p - streambase - SMFC_JPEG_MARKER_LEN);

	len = get_unaligned_be16(p);
	ns = p[2];
	if ((ns != 3 && ns != 1) || len != 6 + 2 * ns || p + len > streamend) {
		dev_err(ctx->smfc->dev,
			"Unsupported SOS segment len %u ns %u\n", len, ns);
		return -EINVAL;
	}

	if (ctx->num_components != 0 && ctx->num_components != ns) {
		dev_err(ctx->smfc->dev,
			"Component count differs in Nf(%u) and Ns(%u)\n",
			ctx->num_components, ns);
		return -EINVAL;
	}

	ctx->num_components = ns;
	p += 3;

	for (i = 0; i < ns; i++, p += 2) {
		u8 cs = p[0];
		u8 td_ta = p[1];

		if (cs < 1 || cs > 3 || ((td_ta >> 4) & 0xF) > 1 ||
		    (td_ta & 0xF) > 1) {
			dev_err(ctx->smfc->dev,
				"Invalid component %d data %02x%02x in SOS\n",
				i, p[0], p[1]);
			return -EINVAL;
		}

		ctx->huffman_tables->compsel[cs - 1].idx_dc = (td_ta >> 4) & 0xF;
		ctx->huffman_tables->compsel[cs - 1].idx_ac = td_ta & 0xF;
	}

	*cursor += len;
	return 0;
}

int smfc_parse_jpeg_header(struct smfc_ctx *ctx, struct vb2_buffer *vb)
{
	const u8 *streambase = vb2_plane_vaddr(vb, 0);
	size_t payload = vb2_get_plane_payload(vb, 0);
	const u8 *cursor, *streamend;
	int ret;

	if (!streambase || payload < SMFC_JPEG_MARKER_LEN) {
		dev_err(ctx->smfc->dev, "Missing or empty JPEG input buffer\n");
		return -EINVAL;
	}

	cursor = streambase;
	streamend = streambase + payload;
	ctx->num_components = 0;
	ctx->stream_hfactor = 0;
	ctx->stream_vfactor = 0;

	if (!smfc_alloc_tables(ctx))
		return -ENOMEM;

	if (cursor[0] != 0xFF || cursor[1] != 0xD8) {
		dev_err(ctx->smfc->dev, "SOI marker not found\n");
		return -EINVAL;
	}
	cursor += 2;

	while (cursor + SMFC_JPEG_MARKER_LEN <= streamend) {
		u8 prefix = *cursor++;
		u8 marker = *cursor++;
		u16 len;

		if (prefix != 0xFF) {
			dev_err(ctx->smfc->dev, "Invalid marker prefix %#02x\n",
				prefix);
			return -EINVAL;
		}

		/* Skip padding 0xFF bytes and restart/RST markers without payload */
		while (marker == 0xFF && cursor < streamend)
			marker = *cursor++;

		if (marker == 0x00 || marker == 0x01 ||
		    (marker >= 0xD0 && marker <= 0xD7))
			continue;

		switch (marker) {
		case 0xC4: /* DHT */
			ret = smfc_parse_dht(ctx, &cursor, streamend);
			if (ret)
				return ret;
			break;
		case 0xDB: /* DQT */
			ret = smfc_parse_dqt(ctx, &cursor, streamend);
			if (ret)
				return ret;
			break;
		case 0xC0: /* SOF0 */
			ret = smfc_parse_frameheader(ctx, &cursor, streamend);
			if (ret)
				return ret;
			break;
		case 0xDA: /* SOS */
			return smfc_parse_scanheader(ctx, streambase,
						     &cursor, streamend);
		case 0xD9: /* EOI */
			dev_err(ctx->smfc->dev,
				"EOI found before SOS during header parsing\n");
			return -EINVAL;
		default:
			if ((marker & 0xF0) == 0xC0) {
				dev_err(ctx->smfc->dev,
					"Unsupported SOF marker 0xFF%02X\n",
					marker);
				return -EINVAL;
			}

			if (cursor + 2 > streamend)
				return -EINVAL;

			len = get_unaligned_be16(cursor);
			if (len < 2 || cursor + len > streamend) {
				dev_err(ctx->smfc->dev,
					"Invalid segment 0xFF%02X length %u\n",
					marker, len);
				return -EINVAL;
			}
			cursor += len;
			break;
		}
	}

	dev_err(ctx->smfc->dev, "SOS marker not found in JPEG stream\n");
	return -EINVAL;
}
