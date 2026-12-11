/* Multitone's boot check of the working project, and the working project's +Drive stamp (mtdata.h; the Multitone
 * repository's spec/envelope.md 6, spec/data-rule.md 5.2). Plain C, no stock address: the caller reads the +Drive.
 * Wishes and stage 1's stock 1.12 run these same lines (csrc/mtdata/boot112.c is the stock 1.12 glue both use).
 *
 * Stock 1.12's working project (measured 2026-11-26 in stock 1.12's MAIN OS):
 *   - two banks of 0x8000 sectors, A at 0x40000 and B at 0x48000 (the table 0x401ffb08); each holds the 12,890,388 B
 *     image stock keeps at 0x405ce85c;
 *   - at power-on (0x400f2168) bank A's first 256 B are read and checked (0x400bb5e8: 'COKi', the word at +12 at most
 *     240, the sum at +4); valid: bank A is current; else bank B the same way; else none (its older file form);
 *   - the session writes the image at power-off only (the power-fail interrupt's handler 0x400f19b4, through the
 *     driver's DMA), into the OTHER bank (0x40296048 = current + 1 & 1, set by 0x400f2008 from the application
 *     task, 0x4002f170), and then zeroes the old bank's first byte. The OS upgrade (0x401091a4) writes the same way
 *     through 0x400dbde4 -> 0x400f1f8a.
 * So the bank that is current at a power-on is the one the last session wrote. The working project's stamp is
 * written AHEAD, by the session that will write: tie = the first sector of the bank its power-off will write. At the
 * next power-on, a stamp whose tie is not the current bank was not followed by that write (no power-off write, or
 * another firmware's session wrote since): the project counts as unstamped. (Not caught: a firmware without the
 * kernel running two sessions in a row after ours, landing on the same bank again; its project then reads as ours.)
 *
 * The current bank's stamp is kept (2026-12-10, measured on the DN2: Wishes -> RIFT by PICK + RESTART). A restart
 * makes no power-off write, so the claim a session wrote ahead (its next bank) is never followed by that write, and
 * it had overwritten the one stamp that said who wrote the CURRENT bank: the next firmware found no stamp for the
 * current bank and opened another firmware's project as stock's own (RIFT opened a Wishes project, its machine types
 * clamped by stock's LOAD). Now the stamp sector holds two stamps of the same format, each in its own half
 * (MT_WS_HALF): the first half the latest claim (what every reader before this one reads), the second half the stamp
 * of the bank that was current at this power-on, carried over by every claim (mt_ws_keep at the boot check,
 * mt_ws_claim). The boot check takes the first half tied to the current bank, else the second. A firmware built
 * before this writes the first half only and zeroes the second (mt_stamp_sector): after it, as before.
 */
#include "boot.h"

static mt_u32 be32(const mt_u8 *p)
{
    return (mt_u32)p[0] << 24 | (mt_u32)p[1] << 16 | (mt_u32)p[2] << 8 | p[3];
}

/* a stamp inside one half of the stamp sector (its length leaves its CRC inside the half), tied to TIE -> 1 */
static int ws_half(const mt_u8 *h, mt_u32 tie, const mt_u8 **ksec, mt_u32 *klen)
{
    if (((mt_u32)h[6] << 8 | h[7]) > MT_WS_HALF - 16u)
        return 0;
    return mt_stamp_read(h, tie, ksec, klen);
}

/* stock's own check of a bank's first 256 B (0x400bb5e8, 0x400bb4ce), without its side effect */
int mt_ws_header_ok(const mt_u8 *h)
{
    mt_u32 n, k, sum = 0;

    if (be32(h) != 0x434F4B69u)                 /* 'COKi' */
        return 0;
    if (be32(h + 12) > 240u)
        return 0;
    n = (be32(h + 12) + 8u) >> 2;               /* words from +8: at most 62, inside the 256 B stock reads */
    for (k = 1; k <= n; k++)
        sum += be32(h + 8u + 4u * (k - 1u)) ^ k;
    return sum == be32(h + 4);
}

/* the working project's "unsaved changes" byte in its bank's header (stock 1.12: offset 0x3E of the image,
 * 0x405ce89a in RAM, read by 0x400bb870, written by 0x400bb82c: set by an edit, cleared by SAVE, LOAD, NEW and the
 * empty project; stock's LOAD asks "ANY CHANGES WILL BE LOST" when it is set). Inside the header's sum. */
int mt_ws_unsaved(const mt_u8 *h)
{
    return h[0x3E] != 0;
}

/* the current bank at this power-on, as stock will choose it -> MT_WS_BANK_A / _B, or 0: none, or a read failed */
mt_u32 mt_ws_current(const struct mt_io *io, mt_u8 *buf)
{
    if (io->read(MT_WS_BANK_A, buf))
        return 0;
    if (mt_ws_header_ok(buf))
        return MT_WS_BANK_A;
    if (io->read(MT_WS_BANK_B, buf))
        return 0;
    return mt_ws_header_ok(buf) ? MT_WS_BANK_B : 0;
}

/* the bank this session's power-off will write, from the current one (0x400f2008: none current -> bank A) */
mt_u32 mt_ws_next(mt_u32 current)
{
    return current == MT_WS_BANK_A ? MT_WS_BANK_B : MT_WS_BANK_A;
}

/* the kernel's section the +Drive stamps carry: LAST = ME, USES = U (spec/envelope.md 6) -> its length, or 0 */
mt_u32 mt_ksec_build(mt_u8 *out, mt_u32 max, const mt_u8 *me, const struct mt_uses *u)
{
    mt_u8 uses[16u + 2u * MT_USES_MAX];
    mt_u32 k, n = 16u + 2u * u->n;
    int len;

    for (k = 0; k < 16u; k++)
        uses[k] = u->types[k];
    for (k = 0; k < u->n; k++) {
        uses[16u + 2u * k] = (mt_u8)(u->sec[k] >> 8);
        uses[17u + 2u * k] = (mt_u8)u->sec[k];
    }
    len = mt_tlv_put(out, 0u, MT_K_LAST, me, MT_ID_BODY, max);
    if (len > 0)
        len = mt_tlv_put(out, (mt_u32)len, MT_K_USES, uses, n, max);
    return len > 0 ? (mt_u32)len : 0u;
}

/* At power-on, before stock reads the working project: may this firmware (ME) open it? BUF: 512 B. -> MT_OK, or
 * the reason (mtdata.h), with the project's LAST into LAST_OUT and the current bank into *BANK (0: none). Any read
 * that fails, any stamp that does not check: unstamped (stock 1.12's project), which a member that opens stock's
 * projects opens. A check never stops a boot. */
int mt_boot_check(const struct mt_self *me, const struct mt_io *io, mt_u8 *buf, mt_u8 *last_out, mt_u32 *bank)
{
    const mt_u8 *ksec = 0;
    mt_u32 klen = 0;

    *bank = mt_ws_current(io, buf);
    if (*bank && !io->read(MT_STAMP_WS, buf) && !mt_stamp_read(buf, *bank, &ksec, &klen)
        && !ws_half(buf + MT_WS_HALF, *bank, &ksec, &klen)) {
        ksec = 0;
        klen = 0;
    }
    return mt_compatible(me, ksec, klen, last_out);
}

/* the stamp of BANK in the stamp sector SEC (either half) into KEEP (MT_WS_HALF bytes) -> 1; none: KEEP zeros, 0 */
int mt_ws_keep(const mt_u8 *sec, mt_u32 bank, mt_u8 *keep)
{
    const mt_u8 *k, *from = 0;
    mt_u32 n, i;

    if (bank && ws_half(sec, bank, &k, &n))
        from = sec;
    else if (bank && ws_half(sec + MT_WS_HALF, bank, &k, &n))
        from = sec + MT_WS_HALF;
    for (i = 0; i < MT_WS_HALF; i++)
        keep[i] = from ? from[i] : 0u;
    return from != 0;
}

/* the working project's stamp for the session that writes it next: BUF (512 B) to be written at MT_STAMP_WS. KEEP
 * (0: none): mt_ws_keep's copy of the current bank's stamp, carried into the second half when it is the stamp of the
 * bank this claim does not name and the claim leaves it room */
int mt_ws_claim(mt_u8 *buf, mt_u32 next_bank, const mt_u8 *ksec, mt_u32 klen, const mt_u8 *keep)
{
    const mt_u8 *k;
    mt_u32 n, i;

    if (mt_stamp_sector(buf, next_bank, ksec, klen))
        return -1;
    if (keep && klen <= MT_WS_HALF - 16u && ws_half(keep, mt_ws_next(next_bank), &k, &n))
        for (i = 0; i < MT_WS_HALF; i++)
            buf[MT_WS_HALF + i] = keep[i];
    return 0;
}

/* a project slot just written by stock (0x40040190 returned true): its stamp, tied to the slot's first sector as it
 * now is on the +Drive (read back), at MT_STAMP_SLOT(SLOT) */
int mt_slot_stamp(const struct mt_io *io, mt_u32 slot, mt_u8 *buf, const mt_u8 *ksec, mt_u32 klen)
{
    mt_u32 tie;

    if (slot > 128u || io->read(mt_slot_sector(slot), buf))
        return -1;
    tie = mt_slot_tie(buf);                     /* (slotchk.c: the same tie the slot check reads) */
    if (mt_stamp_sector(buf, tie, ksec, klen))
        return -1;
    return io->write(MT_STAMP_SLOT(slot), buf) ? -1 : 0;
}
