/* Multitone's boot check of the working project and the +Drive stamps after stock's writes (boot.c: plain C, no stock
 * address; boot112.c: the stock 1.12 glue Wishes and stage 1 share). */
#ifndef MTDATA_BOOT_H
#define MTDATA_BOOT_H

#include "mtdata.h"
#include "slotchk.h"                            /* mt_slot_sector, mt_slot_tie: a slot's first sector, its tie */

#define MT_WS_BANK_A 0x40000u           /* stock 1.12's working project, bank A's first sector (0x401ffb08) */
#define MT_WS_HALF 256u                 /* the stamp sector's halves: the latest claim, the current bank's kept (boot.c) */
#define MT_WS_BANK_B 0x48000u           /* ... bank B's */

/* the +Drive, as the caller reaches it: one 512 B sector -> 0 ok */
struct mt_io {
    int (*read)(mt_u32 sector, mt_u8 *buf);
    int (*write)(mt_u32 sector, const mt_u8 *buf);
};

int mt_ws_header_ok(const mt_u8 *h);
int mt_ws_unsaved(const mt_u8 *h);      /* the header's "unsaved changes" byte (0x3E) */
mt_u32 mt_ws_current(const struct mt_io *io, mt_u8 *buf);
mt_u32 mt_ws_next(mt_u32 current);
mt_u32 mt_ksec_build(mt_u8 *out, mt_u32 max, const mt_u8 *me, const struct mt_uses *u);
int mt_boot_check(const struct mt_self *me, const struct mt_io *io, mt_u8 *buf, mt_u8 *last_out, mt_u32 *bank);
int mt_ws_keep(const mt_u8 *sec, mt_u32 bank, mt_u8 *keep);
int mt_ws_claim(mt_u8 *buf, mt_u32 next_bank, const mt_u8 *ksec, mt_u32 klen, const mt_u8 *keep);
/* a slot just written: its stamp (tie = the CRC-32 of the slot's first sector, read back) -> 0 written, else -1 */
int mt_slot_stamp(const struct mt_io *io, mt_u32 slot, mt_u8 *buf, const mt_u8 *ksec, mt_u32 klen);

/* -- the stock 1.12 glue (boot112.c), the same in Wishes and stage 1 ------------------------------------------------ */

/* what the build gives it: its identity and what the live project uses */
int mt112_self(struct mt_self *s);
void mt112_uses(struct mt_uses *u);
mt_u32 mt112_switched(void);            /* a count that moves when stock's project LOAD or NEW succeeds */

void mt112_boot(void);                  /* at 0x400cf0f2, before stock reads the working project */
int mt112_poll(void *screen);           /* every UI pass (the isDirty site): 1 when it opened a window (draw now) */
void mt112_slot_written(mt_u32 slot, mt_u32 ok);    /* after stock's slot write 0x40040190 */

extern volatile mt_u32 mt112_armed;     /* 1: the working project is held (stock's power-off write skipped) */
extern volatile mt_u32 mt112_state;     /* boot112.c's MT112_* */
extern volatile mt_u32 mt112_unsaved;   /* 1: the held project had unsaved changes (its header's byte) */
extern volatile mt_u32 mt112_asked;     /* 0 not, 1 open, 2 YES (NEW), 3 NO (LOAD: held until it), 4 could not ask */

#endif
