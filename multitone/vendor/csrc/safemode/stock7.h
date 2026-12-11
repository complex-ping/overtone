/* SAFE MODE with Elektron's stock DSP program ("dual boot", docs/design/system/safe-mode-stock-dsp.md, stage 1).
 *
 * The +Drive keeps ONE copy of stock Digitone II OS 1.12's section 7 exactly as Elektron's .syx stores it (the
 * aPLib section: [u32 stream length][u32 byte sum][aPLib stream][pad]). In SAFE MODE the kernel reads it into the
 * uploader's source buffer and hands it to stock's own aPLib depack (0x40136820), so the SHARC gets stock's boot
 * stream from stock's own code path. Only that one section is ever accepted: its length and CRC-32 are constants
 * here, measured on Elektron's file (2026-11-22, dnfw.firmware.load + dnfw.codec.aplib):
 *
 *   stored section 7   602,076 B (1,176 sectors), CRC-32 0x0A87E630
 *   its boot stream    836,956 B, CRC-32 0xB11C7D76 (sha256 336e340a...), 95 blocks
 *
 * Sectors (512 B), below 0x600000 where upstream names nothing (docs/research/coldfire/memory-map.md):
 *
 *   S7_HDR             the header, written LAST (and zeroed FIRST when a new copy starts)
 *   S7_DATA ..         the stored section, whole sectors (the tail of the last one zero)
 *   S7_HDR + S7_SPAN   the end of the reservation (1 + 2,048 sectors: room for the 1 MiB raw stream too)
 *
 * 0x5EE800..0x5EFFFF was never assigned by any version (csrc/include/dmove.h: the old bank lists A end at
 * 0x5EE7FF, the old bank lists B start at 0x5F0000 and are still read once by the v0.69.2 move, so the copy keeps
 * clear of them). */
#ifndef SM_STOCK7_H
#define SM_STOCK7_H

#include <stdint.h>

#define S7_HDR        0x5EE800u
#define S7_DATA       (S7_HDR + 1u)
#define S7_SPAN       (1u + 2048u)
#define S7_END        (S7_HDR + S7_SPAN)            /* first sector past the reservation */

#define S7_MAGIC      0x444E3753u                   /* 'DN7S' */
#define S7_VERSION    1u
#define S7_STORED_LEN 602076u
#define S7_STORED_CRC 0x0A87E630u
#define S7_STREAM_LEN 836956u
#define S7_STREAM_CRC 0xB11C7D76u
#define S7_SECTORS    ((S7_STORED_LEN + 511u) / 512u)     /* 1,176 */
#define S7_CHECKED    24u                           /* the header's bytes its own CRC covers */

#define S7_REFUSE     0x100000u                     /* the uploader's own bound: its stock error path, no program */
#define S7_SRC_ROOM   0x100000u                     /* the uploader's source buffer (malloc 0x100000 at 0x400cf6b0) */
#define S7_CHUNK      0x10000u                      /* the stock driver's largest call */

_Static_assert(S7_SECTORS + 1u <= S7_SPAN, "the stored section fits its reservation");
_Static_assert(S7_STORED_LEN <= S7_SRC_ROOM, "the stored section fits the uploader's source buffer");
_Static_assert(S7_STREAM_LEN + 1u <= 0x100000u, "0x03 + the stream fits the uploader's bound");
_Static_assert(S7_HDR >= 0x5E0000u + 2u * 64u * 464u, "after the old bank lists A (dmove.h DM_BLA_OLD + DM_BL_N)");
_Static_assert(S7_END <= 0x5F0000u, "before the old bank lists B (dmove.h DM_BLB_OLD), read once by the move");

/* the header sector: big-endian words, the rest of the sector zero */
#define S7_H_MAGIC    0u
#define S7_H_VERSION  4u
#define S7_H_SLEN     8u
#define S7_H_SCRC     12u
#define S7_H_TLEN     16u
#define S7_H_TCRC     20u
#define S7_H_CHECK    24u

static inline uint32_t s7_get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static inline void s7_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* CRC-32 (IEEE, zlib's), continued: c = s7_crc_more(0xFFFFFFFF, ...); result ~c */
static inline uint32_t s7_crc_more(uint32_t c, const uint8_t *b, uint32_t n)
{
    while (n--) {
        c ^= *b++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c;
}

/* 1 when the 512-byte header H is stock 1.12's section 7, as this build knows it */
static inline int s7_header_ok(const uint8_t *h)
{
    return s7_get32(h + S7_H_MAGIC) == S7_MAGIC && s7_get32(h + S7_H_VERSION) == S7_VERSION
        && s7_get32(h + S7_H_SLEN) == S7_STORED_LEN && s7_get32(h + S7_H_SCRC) == S7_STORED_CRC
        && s7_get32(h + S7_H_TLEN) == S7_STREAM_LEN && s7_get32(h + S7_H_TCRC) == S7_STREAM_CRC
        && s7_get32(h + S7_H_CHECK) == ~s7_crc_more(0xFFFFFFFFu, h, S7_CHECKED);
}

#endif
