// SPDX-License-Identifier: GPL-2.0-only
/*
 * ponfigurator: the sysupgrade image, as target/linux/lantiq/image/Makefile builds it for this device:
 *     IMAGE/sysupgrade.bin := append-kernel | append-rootfs | pad-rootfs | check-size | append-metadata
 *   append-kernel   the uImage (64-byte header + LZMA kernel), padded inside to a 64 KiB multiple (falcon.mk pad-offset)
 *   append-rootfs   the EROFS image, `blocks << blkszbits` bytes
 *   pad-rootfs      padjffs2 with 4 8 16 64 128 256 (KiB): 0xff to each boundary, then the JFFS2 end mark de ad c0 de
 *   check-size      the file so far <= IMAGE_SIZE (7424k)
 *   append-metadata fwtool -I: an 8-byte header (version 0, flags 0), the metadata JSON, a 16-byte trailer
 *                   {"FWx0", crc32 (no final inversion, over EVERYTHING before the trailer), type 1, pad, size}
 *   a signed one: the same trailer once more, type 0, behind usign's signature of everything before it (fw->n ends before that)
 * A rebuilt image carries no signature: the one of the image it was made from does not hold for other bytes. Every field is
 * re-derived from the bytes and checked on read; a rebuilt image keeps the uImage and the metadata block byte for byte.
 */
#include "fw.h"
#include <string.h>
#include <zlib.h>

#define UIMAGE_MAGIC 0x27051956u
#define FW_MAGIC 0x46577830u	/* "FWx0" */

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}

static uint64_t le64(const uint8_t *p)
{
	return (uint64_t)le32(p + 4) << 32 | le32(p);
}

static uint32_t fwtool_crc(uint32_t state, const uint8_t *p, size_t n)
{
	/* fwtool's crc32_block(): reflected 0xedb88320, the caller's state in and out, no inversion = ~zlib(~state) */
	return ~(uint32_t)crc32(~state, p, (uInt)n);
}

/* padjffs2 <file> 4 8 16 64 128 256 (tools/padjffs2/src/padjffs2.c, no -x, eof mark de ad c0 de) */
static void padjffs2(size_t in_len, struct buf *out)
{
	static const uint8_t mark[4] = { 0xde, 0xad, 0xc0, 0xde };
	uint32_t pad_mask = (4u | 8u | 16u | 64u | 128u | 256u) << 10;
	size_t out_len = in_len;

	while (pad_mask) {
		uint32_t mask = 0;
		int i;

		for (i = 10; i < 32; i++) {
			mask = 1u << i;
			if (pad_mask & mask)
				break;
		}
		in_len = (in_len + mask - 1) & ~((size_t)mask - 1);
		for (i = 10; i < 32; i++) {
			mask = 1u << i;
			if ((in_len & (mask - 1)) == 0)
				pad_mask &= ~mask;
		}
		while (out_len < in_len) {
			uint8_t ff[512];
			size_t k = in_len - out_len > sizeof(ff) ? sizeof(ff) : in_len - out_len;

			memset(ff, 0xff, k);
			buf_add(out, ff, k);
			out_len += k;
		}
		buf_add(out, mark, sizeof(mark));
		out_len += sizeof(mark);
	}
}

int fw_parse(const uint8_t *p, size_t n, struct fwimage *fw, char *err, size_t errlen)
{
	uint8_t hdr[64];
	uint32_t ih_size, tr_size, crc;
	size_t sb, fw_end;
	struct buf pad = { 0 };
	const uint8_t *tr;

	memset(fw, 0, sizeof(*fw));
	if (n < 64 + 1024 + 128 + 16 || be32(p) != UIMAGE_MAGIC) {
		snprintf(err, errlen, "this is not a firmware file of this kind (no uImage header)");
		return -1;
	}
	memcpy(hdr, p, 64);
	memset(hdr + 4, 0, 4);
	if ((uint32_t)crc32(0, hdr, 64) != be32(p + 4)) {
		snprintf(err, errlen, "the firmware file's kernel header is damaged (header checksum)");
		return -1;
	}
	ih_size = be32(p + 12);
	if (ih_size > n - 64) {
		snprintf(err, errlen, "the firmware file is truncated (the kernel is cut short)");
		return -1;
	}
	if ((uint32_t)crc32(0, p + 64, ih_size) != be32(p + 24)) {
		snprintf(err, errlen, "the firmware file's kernel is damaged (data checksum)");
		return -1;
	}
	fw->kernel_len = 64 + (size_t)ih_size;
	if (fw->kernel_len % ERASE_BLOCK) {
		snprintf(err, errlen, "the kernel does not end on a 64 KiB boundary (not a firmware file of this release)");
		return -1;
	}
	sb = fw->kernel_len + 1024;
	if (sb + 128 > n || le32(p + sb) != 0xe0f5e1e2u) {
		snprintf(err, errlen, "no EROFS file system after the kernel (not a firmware file of this release)");
		return -1;
	}
	if (p[sb + 12] < 9 || p[sb + 12] > 16) {
		snprintf(err, errlen, "the file system's block size is not one this program knows");
		return -1;
	}
	fw->rootfs_len = (size_t)le32(p + sb + 0x24) << p[sb + 12];
	fw->build_time = le64(p + sb + 0x18);
	if (fw->rootfs_len > n - fw->kernel_len) {
		snprintf(err, errlen, "the firmware file is truncated (the file system is cut short)");
		return -1;
	}
	padjffs2(fw->kernel_len + fw->rootfs_len, &pad);
	fw_end = fw->kernel_len + fw->rootfs_len + pad.n;
	if (fw_end + 8 + 16 > n || memcmp(p + fw->kernel_len + fw->rootfs_len, pad.p, pad.n)) {
		buf_free(&pad);
		snprintf(err, errlen, "the padding after the file system is not what the build writes (truncated or modified)");
		return -1;
	}
	buf_free(&pad);
	/* a signed release: its signature, over all before it, is the last piece. The firmware is what it covers; one built from it has none */
	tr = p + n - 16;
	if (be32(tr) == FW_MAGIC && !tr[8] && be32(tr + 12) >= 16 && be32(tr + 12) <= n - fw_end - 8 - 16) {
		n -= be32(tr + 12);
		tr = p + n - 16;
	}
	if (be32(tr) != FW_MAGIC) {
		snprintf(err, errlen, "the firmware file has no metadata trailer (truncated or not a sysupgrade image)");
		return -1;
	}
	if (tr[8] != 1) {
		snprintf(err, errlen, "the firmware file does not end with its metadata (truncated or modified)");
		return -1;
	}
	tr_size = be32(tr + 12);
	if (tr_size != n - fw_end) {
		snprintf(err, errlen, "the metadata trailer does not end the file where the build puts it (truncated or modified)");
		return -1;
	}
	fw->meta_off = fw_end;
	fw->meta_len = tr_size - 16;
	if (memcmp(p + fw_end, "\0\0\0\0\0\0\0\0", 8) || p[fw_end + 8] != '{') {
		snprintf(err, errlen, "the metadata block is not fwtool's (version 0, JSON)");
		return -1;
	}
	crc = fwtool_crc(0xffffffffu, p, n - 16);
	if (crc != be32(tr + 4)) {
		snprintf(err, errlen, "the firmware file is damaged (metadata checksum)");
		return -1;
	}
	fw->p = p;
	fw->n = n;
	return 0;
}

void fw_assemble(const struct fwimage *in, const uint8_t *rootfs, size_t rootfs_len, struct buf *out)
{
	uint8_t tr[16];

	memset(out, 0, sizeof(*out));
	buf_add(out, in->p, in->kernel_len);
	buf_add(out, rootfs, rootfs_len);
	padjffs2(in->kernel_len + rootfs_len, out);
	buf_add(out, in->p + in->meta_off, in->meta_len);
	memset(tr, 0, sizeof(tr));
	put_be32(tr, FW_MAGIC);
	tr[8] = 1;
	put_be32(tr + 12, (uint32_t)(in->meta_len + 16));
	put_be32(tr + 4, fwtool_crc(0xffffffffu, out->p, out->n));
	buf_add(out, tr, sizeof(tr));
}

size_t fw_over_kb(size_t kernel_len, size_t rootfs_len, size_t *free_blocks)
{
	size_t end = kernel_len + rootfs_len, room = SLOT_IMAGE0 - MIN_OVERLAY_BLOCKS * ERASE_BLOCK;
	size_t used = (end + ERASE_BLOCK - 1) / ERASE_BLOCK * ERASE_BLOCK;

	*free_blocks = used <= SLOT_IMAGE0 ? (SLOT_IMAGE0 - used) / ERASE_BLOCK : 0;
	return end > room ? (end - room + 1023) / 1024 : 0;
}
