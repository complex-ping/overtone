/* The stock 1.12 bytes Multitone relies on in a guest (docs/design/multitone/format-guard.md, section 9.2): one table
 * for the kernel's boot check (kernel.c sites_ok: a guest that does not hold them is not booted, MT_WHY_SITE) and the
 * receiver's install check (guestrx.c, at END: the slot is refused with the entry's reason). Each entry: the address
 * in MAIN OS (base 0x40000400), its length, the reason word (code << 8 | index) and its offset in mt_fg_bytes.
 *
 *   SITE 1    0x401353AE  8 B  the SPI NOR read routine's entry (the kernel's jmp mt_read: R1)
 *   SITE 2    0x4012681C  6 B  OsUpgradeStart's job call (the kernel's moveq #0: U)
 *   SITE 3    0x4002ED56 40 B  the boot task's MmcFs, its state call (the kernel's jsr mt_fg_state at 0x4002ED5E: FG)
 *                              and the whole format decision after it
 *   ANCHOR 1  0x400004E8 10 B  the start-up's store of the bootstrap's flags word into 0x40287A60
 *   ANCHOR 2  0x4012C3AE 12 B  the eMMC init's store of MT_READY (0x4461C68C)
 *   ANCHOR 3  0x4012C48C 12 B  the test of MT_READY before the mount
 *   ANCHOR 4  0x4012D484 16 B  the state routine mt_fg_state calls
 *   ANCHOR 5  0x4002EB40  6 B  the job's FORMAT call (jsr 0x4012F612)
 *   ANCHOR 6  0x4002EBB2  6 B  the job's factory content call (jsr 0x4012F8E8)
 * The same constants are the conformance kit's (mtkit/guest.py SITES, ANCHORS) and the web installer's. */
#ifndef MT_FGSITES_H
#define MT_FGSITES_H

#include <stdint.h>

/* the receiver's reason codes (its BEGIN / BEGIN2 / END reply: a u32 code << 8 | index after the status' data) */
enum {
    MT_RX_OK = 0, MT_RX_V1 = 1, MT_RX_HEADER = 2, MT_RX_PRODUCT = 3, MT_RX_VERSION = 4, MT_RX_ENTRY = 5,
    MT_RX_SITE = 6, MT_RX_ANCHOR = 7, MT_RX_RAM = 8, MT_RX_SLOT = 9, MT_RX_BASE = 10, MT_RX_ROOM = 11,
    MT_RX_IDENT = 12
};
#define MT_RX_WHY(code, index) ((uint32_t)(code) << 8 | (uint32_t)(index))

struct mt_fgsite {
    uint32_t va;
    uint16_t why;                                /* MT_RX_WHY(MT_RX_SITE or MT_RX_ANCHOR, its index) */
    uint8_t len, at;                             /* its bytes: mt_fg_byte(at .. at + len - 1) */
};

#define MT_FG_SITE_VA   0x4002ED5Eu              /* the boot task's `jsr 0x4012D484`, inside SITE 3 */
#define MT_FG_SITES     9u

/* MT1_KERNEL (stage 1's kernel chunk, 2026-12-11): one copy of the two tables, kernel.c's (MT1_KERNEL_DEFS), not one
 * per file that includes this (kernel.c and guestrx.c, 188 B each); every other build keeps its own static copy */
#if defined(MT1_KERNEL) && !defined(MT1_KERNEL_DEFS)
extern const uint8_t mt_fg_bytes[116];
#else
#ifdef MT1_KERNEL
#define MT_FG_LINK
extern const uint8_t mt_fg_bytes[116];
#else
#define MT_FG_LINK static
#endif
MT_FG_LINK const uint8_t mt_fg_bytes[116] = {
    0x4F, 0xEF, 0xFF, 0xF4, 0x48, 0xD7, 0x04, 0x0C,                                       /*   0 SITE 1 */
    0x4E, 0xB9, 0x40, 0x12, 0x9C, 0x56,                                                   /*   8 SITE 2 */
    0x4E, 0xB9, 0x40, 0x18, 0xE0, 0xA8, 0x2F, 0x00, 0x4E, 0xB9, 0x40, 0x12, 0xD4, 0x84,   /*  14 SITE 3 */
    0x58, 0x8F, 0x72, 0x01, 0xB2, 0x80, 0x67, 0x0E, 0x2A, 0x39, 0x40, 0x28, 0x7A, 0x60,
    0x08, 0x05, 0x00, 0x04, 0x67, 0x00, 0x0E, 0x68, 0x78, 0x01, 0x7A, 0x01,
    0x41, 0xEF, 0x00, 0x04, 0x23, 0xD0, 0x40, 0x28, 0x7A, 0x60,                           /*  54 ANCHOR 1 */
    0x44, 0x61, 0xC6, 0xB0, 0x72, 0x01, 0x23, 0xC1, 0x44, 0x61, 0xC6, 0x8C,               /*  64 ANCHOR 2 */
    0x4A, 0xB9, 0x44, 0x61, 0xC6, 0x8C, 0x56, 0xC0, 0x71, 0x00, 0x44, 0x80,               /*  76 ANCHOR 3 */
    0x4F, 0xEF, 0xFF, 0xEC, 0x48, 0xD7, 0x04, 0x0C, 0x20, 0x7C, 0x00, 0x01, 0xE0, 0x30,   /*  88 ANCHOR 4 */
    0x24, 0x6F,
    0xB1, 0x46, 0xBF, 0xED, 0x09, 0xED,                                                   /* 104 ANCHOR 5 (^0xFF) */
    0xB1, 0x46, 0xBF, 0xED, 0x07, 0x17,                                                   /* 110 ANCHOR 6 (^0xFF) */
};
#endif

/* ANCHORS 5 and 6 (bytes 104..115) are stored XOR 0xFF (2026-11-28): stock's FORMAT and factory calls
 * (`jsr 0x4012F612`, `jsr 0x4012F8E8`) never appear as data in the chunk, so the kit's store-writers check sees
 * stock's own counts. Every comparison reads through mt_fg_byte. */
#define MT_FG_XOR_AT 104u
static inline uint8_t mt_fg_byte(uint32_t i)
{
    return i >= MT_FG_XOR_AT ? (uint8_t)(mt_fg_bytes[i] ^ 0xFFu) : mt_fg_bytes[i];
}

#if defined(MT1_KERNEL) && !defined(MT1_KERNEL_DEFS)
extern const struct mt_fgsite mt_fg_sites[MT_FG_SITES];
#else
#ifdef MT1_KERNEL
extern const struct mt_fgsite mt_fg_sites[MT_FG_SITES];
#endif
MT_FG_LINK const struct mt_fgsite mt_fg_sites[MT_FG_SITES] = {
    {0x401353AEu, MT_RX_WHY(MT_RX_SITE, 1), 8, 0},
    {0x4012681Cu, MT_RX_WHY(MT_RX_SITE, 2), 6, 8},
    {0x4002ED56u, MT_RX_WHY(MT_RX_SITE, 3), 40, 14},
    {0x400004E8u, MT_RX_WHY(MT_RX_ANCHOR, 1), 10, 54},
    {0x4012C3AEu, MT_RX_WHY(MT_RX_ANCHOR, 2), 12, 64},
    {0x4012C48Cu, MT_RX_WHY(MT_RX_ANCHOR, 3), 12, 76},
    {0x4012D484u, MT_RX_WHY(MT_RX_ANCHOR, 4), 16, 88},
    {0x4002EB40u, MT_RX_WHY(MT_RX_ANCHOR, 5), 6, 104},
    {0x4002EBB2u, MT_RX_WHY(MT_RX_ANCHOR, 6), 6, 110},
};
#undef MT_FG_LINK
#endif

#endif
