/* The slot-header recorder (MTHL; the User, 2026-11-30; docs/design/multitone/hdrlog.md): one entry appended to the
 * ring in sector HL_SECTOR before a firmware receiver clears or writes a slot's header. One code, two homes:
 *   Wishes      guestrx.c includes this file and calls hl_record with its own sector buffer (`sec`);
 *   stage 1     the kernel's 64 KiB has no room for it (112 B free on 2026-11-30), so it lives in the debug chunk
 *               (s1dbg.c includes this file; its own buffer), which the kernel's receiver calls through the chunk's
 *               head (s1rx.c hl_log: s1dbg_head.hlog, head version 2). A stage 1 without that chunk records nothing.
 * A recorder read or write that fails never changes the command: it is counted (hl_fails) and the next entry stored
 * carries the count (the sector's "lost" word).
 *
 *   sector   0 'MTHL' | 4 u16 layout 1 | 6 u16 size 512 | 8 u32 next: the sequence number the next entry gets (entry
 *            k is at index k & 15) | 12 u32 lost: entries not stored (a failed read or write) | 16 16 entries x 24 B |
 *            400 zeros | 508 CRC-32 of 0..507. A sector that does not check (never written, erased) starts afresh at
 *            sequence 0.
 *   entry    0 u32 seq | 4 u8 cmd (2 BEGIN, 8 BEGIN2, 6 FORGET, 4 END, 0x46 REMOVE FIRMWARE's FORGET) | 5 u8 slot |
 *            6 u16 the request's seq (0: REMOVE FIRMWARE, no request) | 8 u8 who (1 stage 1, 2 Wishes booted as a
 *            guest, 3 Wishes flashed as the OS) | 9 u8 the registry number answering (0 stock 1.12, 3 Wishes) | 10 u8
 *            the slot this firmware was booted from (a guest; else 0) | 11 u8 flags: bit 0 the slot's header was
 *            valid just before (magic MTSL, version 1 or 2, its CRC: hl_was) | 12 u32 the stage 1 build id (the kernel's head at MT_LOAD: mt_head.build; 0 when
 *            there is none) | 16 u32 stock's frame clock 0x4058F8D4 (1,500 a second, from 0 at each power-on) | 20 u16
 *            this boot's tag (DMA timer 0 at the boot's first entry, odd: never 0) | 22 u16 the entry's number in
 *            this boot (1, 2, ...). No boot count exists on the DN2: the tag tells boots apart.
 * Word stores: the ColdFire is big-endian and the buffer is word-aligned, so each word is the layout's u32. */
#ifndef MT_HLREC_H
#define MT_HLREC_H

#include <stdint.h>
#include "s1.h"
#include "mt.h"

#define HL_SECTOR  (MT1_DRV_BASE + 0xE0u)        /* part 0's free gap, below MTER (0x4D80F0..F3) */
#define HL_MAGIC   0x4D54484Cu                   /* 'MTHL' */
#define HL_LAYOUT  0x00010200u                   /* u16 layout 1, u16 size 512 */
#define HL_AT      16u
#define HL_ESZ     24u
#define HL_N       16u                           /* (a power of two: no division) */
#define HL_CRC_AT  508u
#define HL_REMOVE  0x46u
#define HL_RD      ((int (*)(uint32_t, uint32_t, void *))0x4012C87Au)        /* stock 1.12's +Drive read */
#define HL_WR      ((int (*)(uint32_t, uint32_t, const void *))0x4012CA60u)  /* and write */
#define HL_FRAMES  (*(volatile const uint32_t *)0x4058F8D4u)
#define HL_DTCN0   (*(volatile const uint32_t *)0xFC07000Cu)

static uint32_t hl_fails __attribute__((section(".data"))) = 0;   /* entries not stored since the last one stored */
static uint32_t hl_tag __attribute__((section(".data"))) = 0, hl_count __attribute__((section(".data"))) = 0;

static uint32_t hl_crc(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

/* 1: slot SLOT's header sector (read into W) holds a header that checks (MTSL, v1 or v2, its CRC); the bounds checks
 * stage 1 adds (mt1_slot2_room) left out: a "was there" flag, not a boot decision */
static uint32_t hl_was(uint32_t *w, uint32_t slot)
{
    if (slot == 0 || slot >= 63u || HL_RD(MT1_SLOT_SECTOR(slot), 512u, w) || w[0] != MT1_MAGIC_SLOT)
        return 0;
    if (w[1] == MT1_VERSION)
        return w[15] == hl_crc((const uint8_t *)w, 60u);
    return w[1] == MT1_VERSION2 && w[31] == hl_crc((const uint8_t *)w, 124u);
}

/* CMD on SLOT, the request's seq HSEQ; WHO = who << 24 | number << 16 | booted slot << 8 (the flags byte is added
 * here). BUF: a 512-byte, word-aligned buffer the caller may lose */
static void hl_record(uint8_t *buf, uint32_t cmd, uint32_t slot, uint32_t hseq, uint32_t who)
{
    const volatile struct mt_head *hd = (const volatile struct mt_head *)MT_LOAD;
    uint32_t *w = (uint32_t *)buf, next = 0, lost = 0;
    uint32_t op = cmd << 24 | (slot & 0xFFu) << 16 | (hseq & 0xFFFFu);
    who |= hl_was(w, slot);
    if (HL_RD(HL_SECTOR, 512u, buf)) {
        hl_fails++;
        return;
    }
    if (w[0] == HL_MAGIC && w[1] == HL_LAYOUT && w[HL_CRC_AT / 4u] == hl_crc(buf, HL_CRC_AT)) {
        next = w[2];
        lost = w[3];
    } else {
        for (uint32_t i = 0; i < 128u; i++)      /* none yet, or broken: afresh */
            w[i] = 0;
    }
    if (!hl_tag)
        hl_tag = HL_DTCN0 | 1u;
    uint32_t *e = w + (HL_AT + (next & (HL_N - 1u)) * HL_ESZ) / 4u;
    e[0] = next;
    e[1] = op;
    e[2] = who;
    e[3] = hd->magic == MT_MAGIC_HEAD ? hd->build : 0u;
    e[4] = HL_FRAMES;
    e[5] = hl_tag << 16 | (++hl_count & 0xFFFFu);
    w[0] = HL_MAGIC;
    w[1] = HL_LAYOUT;
    w[2] = next + 1u;
    w[3] = lost + hl_fails;
    w[HL_CRC_AT / 4u] = hl_crc(buf, HL_CRC_AT);
    if (HL_WR(HL_SECTOR, 512u, buf))
        hl_fails++;
    else
        hl_fails = 0;
}

#endif
