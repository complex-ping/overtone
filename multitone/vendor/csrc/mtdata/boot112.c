/* Multitone on stock 1.12: the boot check of the working project, its hold, the LOAD / NEW question and the +Drive
 * stamps after stock's writes (boot.c is the plain part). The same file in Wishes and in stage 1's stock 1.12 (the
 * reference member); each build gives mt112_self, mt112_uses and MT112_DMA, and puts its own hooks (boot112.S) at:
 *
 *   0x400cf0f2  the eMMC-ready point (Wishes' dn7_late, stage 1's mt1_hook): mt112_boot(), before stock reads the
 *               working project (0x400cf102 -> 0x400f2168). Compatible: nothing changes. Not compatible: boot flag
 *               bit 0 (0x40287a60, the Early Start-up Menu's EMPTY RESET: the image read 0x400f21e4 skipped, stock's
 *               empty project built) and the hold armed.
 *   0x400bb4a0  `move.l %d0,0x405ce858` (the empty project's "Write project MRAM" request) -> jsr mt112_mram_store:
 *               skipped while held, replayed at the answer.
 *   0x4002f170  `jsr 0x400f2008` (the application task picks the bank its power-off write will fill; until then
 *               0x40296048 is -1 and the power-fail handler 0x400f19b4 writes nothing) -> jsr mt112_next: deferred
 *               while held, so NOTHING overwrites the other firmware's working project on the +Drive until the
 *               answer; replayed at the answer.
 *   0x4002e464  the UI loop's isDirty (Wishes' wr_poll, stage 1's mt1_poll): mt112_poll(screen): the question, the
 *               answer's work, and the working project's stamp kept up to date.
 *   0x40040282  stock's slot write 0x40040190's exit (`lea 52(%sp),%sp ; rts`) -> jmp mt112_slot_tail: the slot's
 *               stamp after a write that succeeded, the result returned as stock's.
 *
 * The question (the User's decision 2, 2026-11-25), on stock's own ConfirmWindow (0x40112d0e, as SAFE MODE's
 * question.c), over MainScreenView:  "MADE WITH <NAME> <M.m>" / "NEW PROJECT? NO: LOAD"; when the held project's
 * header says it has unsaved changes (its byte 0x3E, boot.c mt_ws_unsaved; the User, 2026-11-26):
 * "<NAME> <M.m>: UNSAVED" / "NEW LOSES IT. NO:LOAD". YES and NO do the same in both.
 *   YES  NEW: the hold released, stock's empty project stays and is the working project from now on;
 *   NO   LOAD: the window closes, the hold stays; the user opens stock's own PROJECT menu, and stock's LOAD PROJECT
 *        (or NEW PROJECT) releases it the moment it succeeds (the build's mt112_switched() count moves).
 * (Opening stock's LOAD list from here, ProjectMenuView's action 0x401ab704 with MainScreenView as its parent, hung
 * the UI task in the emulator, 2026-11-26: its parent must be the PROJECT menu; so the user opens it.)
 * "Save the projects before, if possible": at power-on the other firmware's working project cannot be opened here,
 * so it cannot be saved here; it stays untouched on the +Drive while the question is up (power off now: it is still
 * there for its own firmware to save). No save question is asked before a switch (a USB PICK, a pick in stage 1's
 * PLAY menu): this hold is what keeps the project, its unsaved byte included (the shared-data plan 14.2).
 *
 * Fail open everywhere: no +Drive, a failed read, no identity, a stamp that does not check -> stock's boot as today. */
#include "boot.h"

typedef mt_u32 u32;
typedef mt_u8 u8;

#ifndef MT112_DMA
#define MT112_DMA (BANK_RAM + 0x80000u + 0x3F800u)  /* Wishes: a free 512 B of the bank list staging (normal.c) */
#endif
#define dma ((u8 *)(MT112_DMA))

#define BLK_READ   ((int (*)(u32, u32, void *))0x4012C87Au)     /* the stock block driver: 0 ok */
#define BLK_WRITE  ((int (*)(u32, u32, const void *))0x4012CA60u)
#define BLK_READY  (*(volatile u32 *)0x4461C68Cu)
#define BLK_SECTORS (*(volatile u32 *)0x4461C6B0u)
#define BOOT_FLAGS (*(volatile u32 *)0x40287A60u)
#define FLAG_EMPTY 1u
#define NEXT_BANK  (*(volatile int *)0x40296048)               /* the bank index the power-off write fills, or -1 */
#define MRAM_REQ   (*(volatile u32 *)0x405CE858u)
#define PICK_NEXT  ((void (*)(void))0x400F2008u)
#define FRAMES     (*(volatile u32 *)0x4058F8D4u)               /* the audio ISR's frames, 1,500 a second */
#define REFRESH    3000u                                         /* the working stamp looked at every 2 s */

#define Q_NEW        ((u32 (*)(u32))0x40120544u)
#define Q_STR        ((void (*)(void *, const char *, void *))0x401CEAB8u)
#define Q_STR_FREE   ((void (*)(void *))0x401CD008u)
#define Q_FN_FREE    ((void (*)(void *))0x40188366u)
#define Q_WINDOW     ((void (*)(void *, void *, void *, void *, int))0x40112D0Eu)
#define Q_OPEN       ((void (*)(void *, void *, int))0x4011CB9Eu)
#define Q_COUNT_FREE ((void (*)(void *))0x401883ACu)
#define Q_MAIN_VIEW  0x44648980u
#define Q_BLOCK_VT   0x401DD7E4u
#define Q_BYTES      0x8Cu

#define D_ __attribute__((section(".data")))
volatile u32 mt112_armed D_ = 0;
volatile u32 mt112_state D_ = 0;      /* 0 not run, 1 compatible, 2 held, 3 no drive, 4 no identity, 5 released */
volatile u32 mt112_asked D_ = 0;
volatile u32 mt112_verdict D_ = 0;    /* mt_compatible's answer at power-on */
volatile u32 mt112_bank D_ = 0;       /* the current bank at power-on (0: none) */
volatile u32 mt112_unsaved D_ = 0;    /* the held project's header said "unsaved changes" (2026-11-26, the User) */
volatile u32 mt112_mram_d0 D_ = 0;    /* 0x400bb4a0's value, when it was held back */
volatile u32 mt112_mram_held D_ = 0;
volatile u32 mt112_next_held D_ = 0;  /* 0x4002f170's call, held back */
volatile u32 mt112_loads D_ = 0;      /* releases by stock's own LOAD / NEW (after NO) */
volatile u32 mt112_ws_writes D_ = 0, mt112_slot_writes D_ = 0, mt112_fails D_ = 0;
volatile u32 mt112_ws_last D_ = 0;    /* the bank and CRC of the working stamp written last (0: none) */
static volatile u32 ws_crc D_ = 0, ws_at D_ = 0, pending D_ = 0, switched0 D_ = 0, switched_seen D_ = 0;
static u8 last[MT_ID_BODY] D_;
static u8 ws_keep[MT_WS_HALF] D_;     /* the stamp of the bank current at power-on, carried by every claim (boot.c) */

static int rd(u32 sector, u8 *buf)
{
    return BLK_READ(sector, 512u, buf);
}

static int wr(u32 sector, const u8 *buf)
{
    return BLK_WRITE(sector, 512u, buf);
}

static const struct mt_io io = {rd, wr};

static int drive_ok(void)
{
    return BLK_READY && BLK_SECTORS > MT_STAMP_SLOT(128u);
}

void mt112_boot(void)
{
    struct mt_self me;
    u32 bank = 0;

    if (!drive_ok()) {
        mt112_state = 3;
        return;
    }
    if (mt112_self(&me)) {
        mt112_state = 4;
        return;
    }
    mt112_verdict = (u32)mt_boot_check(&me, &io, dma, last, &bank);
    mt112_bank = bank;
    mt_ws_keep(dma, bank, ws_keep);     /* (DMA holds the stamp sector when BANK is not 0: it checks it again) */
    if (mt112_verdict == MT_OK) {
        mt112_state = 1;
        return;
    }
    if (NEXT_BANK >= 0)
        mt112_next_held = 1;            /* (picked already: picked again at the answer) */
    NEXT_BANK = -1;                     /* (its initial value: no power-off write until the application task picks) */
    if (bank && !rd(bank, dma) && mt_ws_header_ok(dma))
        mt112_unsaved = (u32)mt_ws_unsaved(dma);
    mt112_armed = 1;
    BOOT_FLAGS |= FLAG_EMPTY;
    mt112_state = 2;
}

/* the kernel's section of the live project, and its working stamp written when it changed (the UI task) */
static void ws_refresh(void)
{
    struct mt_self me;
    struct mt_uses u;
    u8 ksec[96];
    int next = NEXT_BANK;
    u32 klen, bank, crc;

    if (mt112_armed || next < 0 || next > 1 || !drive_ok() || mt112_self(&me))
        return;
    mt112_uses(&u);
    klen = mt_ksec_build(ksec, sizeof ksec, me.id, &u);
    bank = next ? MT_WS_BANK_B : MT_WS_BANK_A;
    if (!klen || mt_ws_claim(dma, bank, ksec, klen, ws_keep))
        return;
    crc = mt_crc32(dma, 512u) ^ bank;
    if (crc == ws_crc)
        return;
    if (wr(MT_STAMP_WS, dma)) {
        mt112_fails++;
        return;
    }
    ws_crc = crc;
    mt112_ws_last = bank;
    mt112_ws_writes++;
}

void mt112_slot_written(u32 slot, u32 ok)
{
    struct mt_self me;
    struct mt_uses u;
    u8 ksec[96];
    u32 klen;

    if (!(ok & 0xFFu) || slot > 128u || !drive_ok() || mt112_self(&me))
        return;
    mt112_uses(&u);
    klen = mt_ksec_build(ksec, sizeof ksec, me.id, &u);
    if (klen && !mt_slot_stamp(&io, slot, dma, ksec, klen))
        mt112_slot_writes++;
    else
        mt112_fails++;
#ifdef MT112_SIDECAR
    {                                   /* 2026-12-10, Wishes: its sample sidecar, written by the UI loop (ident.c) */
        extern void smp_sp_note(u32 slot);
        smp_sp_note(slot);
    }
#endif
}

/* the hold released (either answer): the two held-back steps replayed, as stock would have run them at start-up */
static void release(void)
{
    mt112_armed = 0;
    if (mt112_mram_held)
        MRAM_REQ = mt112_mram_d0;
    if (mt112_next_held)
        PICK_NEXT();
    mt112_mram_held = mt112_next_held = 0;
    switched_seen = 0;                  /* (a later hold counts stock's switches from its own start) */
    mt112_state = 5;
    ws_crc = 0;
}

/* -- the question ------------------------------------------------------------------------------------------------ */

static int ram_ok(u32 a)
{
    return a >= 0x40000000u && a < 0x48000000u && !(a & 3u);
}

static void answer(void *functor, u32 yes)          /* the std::function's invoker: the work is done in the poll */
{
    (void)functor;
    mt112_asked = (yes & 0xFFu) ? 2u : 3u;
    pending = 1;
}

static int manage(u32 *dest, const u32 *src, int op)
{
    if (op == 0)
        dest[0] = 0;
    else if (op == 1)
        dest[0] = (u32)src;
    else if (op == 2) {
        dest[0] = src[0];
        dest[1] = src[1];
    }
    return 0;
}

static char upper(u8 c)
{
    return (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
}

static u32 put_num(char *s, u32 n, u32 v)
{
    if (v >= 100u)
        s[n++] = (char)('0' + v / 100u);
    if (v >= 10u)
        s[n++] = (char)('0' + v / 10u % 10u);
    s[n++] = (char)('0' + v % 10u);
    return n;
}

/* the window's first line, at most 21 characters (stock's line): "MADE WITH <NAME> <major>.<minor>", or, when the
 * held project has unsaved changes, "<NAME> <major>.<minor>: UNSAVED" (the name cut to fit) */
static void title_of(char *s, u32 unsaved)
{
    static const char head[] = "MADE WITH ", tail[] = ": UNSAVED";
    char v[8];
    u32 n = 0, k, vlen = put_num(v, 0, last[4]) + 1u + put_num(v, 0, last[5]);
    u32 room = unsaved ? 21u - 9u - 1u - vlen : 20u - vlen;  /* where the name stops: the whole line is 21 */

    for (k = 0; !unsaved && head[k]; k++)
        s[n++] = head[k];
    for (k = 0; k < 16u && last[24u + k] && n < room; k++)
        s[n++] = upper(last[24u + k]);
    s[n++] = ' ';
    n = put_num(s, n, last[4]);
    s[n++] = '.';
    n = put_num(s, n, last[5]);
    for (k = 0; unsaved && tail[k]; k++)
        s[n++] = tail[k];
    s[n > 21u ? 21u : n] = 0;
}

static void ask(void *screen)
{
    u32 main_view = *(volatile u32 *)Q_MAIN_VIEW;
    char title[24];
    char alloc = 0;
    u32 s_title = 0, s_line = 0, fn[4], sp[2], *blk;

    if (!ram_ok(main_view) || *(volatile u32 *)(main_view + 44u) != (u32)screen)
        return;                                          /* not up yet: the next pass tries again */
    blk = (u32 *)Q_NEW(Q_BYTES);
    if (!ram_ok((u32)blk)) {
        mt112_asked = 4;
        return;
    }
    blk[0] = Q_BLOCK_VT;
    blk[1] = 1;
    blk[2] = 1;
    blk[3] = (u32)blk + 16u;
    fn[0] = 0;
    fn[1] = 0;
    fn[2] = (u32)manage;
    fn[3] = (u32)answer;
    title_of(title, mt112_unsaved);
    Q_STR(&s_title, title, &alloc);
    Q_STR(&s_line, mt112_unsaved ? "NEW LOSES IT. NO:LOAD" : "NEW PROJECT? NO: LOAD", &alloc);
    Q_WINDOW(blk + 4, &s_title, &s_line, fn, 0);
    Q_STR_FREE(&s_line);
    Q_STR_FREE(&s_title);
    Q_FN_FREE(fn);
    sp[0] = (u32)blk + 16u;
    sp[1] = (u32)blk;
    mt112_asked = 1;
    Q_OPEN((void *)main_view, sp, 0);
    Q_COUNT_FREE(&sp[1]);
}

int mt112_poll(void *screen)
{
    if (pending) {
        pending = 0;
        if (mt112_asked == 2u)
            release();                                  /* YES: NEW */
        return 1;                                       /* (NO: held until stock's own LOAD or NEW succeeds) */
    }
    if (mt112_armed) {
        u32 now = mt112_switched();
        if (!switched_seen) {
            switched0 = now;
            switched_seen = 1;
        } else if (now != switched0) {
            mt112_loads++;
            release();                                  /* a project loaded or made new by stock: it is the working one */
            return 0;
        }
        if (!mt112_asked)
            ask(screen);
        return mt112_asked == 1u;
    }
    if (FRAMES - ws_at >= REFRESH) {
        ws_at = FRAMES;
        ws_refresh();
    }
    return 0;
}
