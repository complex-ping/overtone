/* Multitone's check of a slot project before it loads, and the session's read-only slots (the User's decision of
 * 2026-11-25: docs/design/multitone/shared-data-plan.md section 14; the Multitone repository's spec/data-rule.md 5.3).
 *
 * Plain C like the rest of csrc/mtdata: no stock address, no global state; the caller reads the sectors and keeps
 * the read-only set. slotchk112.c is stock 1.12's glue (the hooks, the question), the same for Wishes and stage 1.
 *
 * A stock project slot n (0..127; 128 the temp slot) starts with a 512 B header sector (magic 0xBEEFBACE, or the legacy
 * import magics DN1P / DT1P; anything else: empty). Its stamp is MT_STAMP_SLOT(n) (mtdata.h), tied to that header:
 * tie = mt_crc32 of the whole header sector, read after stock's slot writer 0x40040190 returned. */
#ifndef MT_SLOTCHK_H
#define MT_SLOTCHK_H

#include "mtdata.h"

#define MT_SLOTS_STOCK 129u             /* 0..127, and 128 the temp slot */
#define MT_SLOT_MAGIC 0xBEEFBACEu       /* a stock slot's header magic */
#define MT_QLINE 22u                    /* a question line's room, its zero included (stock's window: 21 a line) */

/* the first sector of stock slot N (0 when N is not a slot) */
mt_u32 mt_slot_sector(mt_u32 n);
/* the tie of a slot stamp: the CRC-32 of the slot's header sector (512 B) */
mt_u32 mt_slot_tie(const mt_u8 *head);
/* -> 1 when HEAD (a slot's header sector) is a project stock would load */
int mt_slot_used(const mt_u8 *head);

/* the verdict before slot N loads, from its header sector HEAD and its stamp sector STAMP (either may be 0: not read)
 * -> MT_OK (also: an empty slot, no stamp, a stamp that does not check or whose tie is not HEAD), or why not; the
 * project's LAST into LAST_OUT (MT_ID_BODY bytes) */
int mt_slot_verdict(const struct mt_self *me, const mt_u8 *head, const mt_u8 *stamp, mt_u8 *last_out);

/* the question's first line from LAST: "MADE WITH <NAME> <VER>", the name upper case, cut to fit MT_QLINE - 1 */
void mt_slot_line(const mt_u8 *last, char *out);

/* the read-only set: SET is MT_RO_WORDS words, all zero at power-on */
#define MT_RO_WORDS ((MT_SLOTS_STOCK + 31u) / 32u)
void mt_ro_mark(mt_u32 *set, mt_u32 n);
int mt_ro_has(const mt_u32 *set, mt_u32 n);

#endif
