/* Multitone's check of a slot project before it loads, and the session's read-only slots, on stock 1.12 (slotchk.h;
 * the User's decision of 2026-11-25, docs/design/multitone/shared-data-plan.md section 14). The same glue for Wishes and for
 * stage 1's stock 1.12 (the reference member): only the patches that reach it are per build (Wishes:
 * dnfw.waverider.coldfire), and the build gives mt_me (its identity) and calls mt_slotchk_poll from its UI loop.
 *
 * 1. Stock's LOAD from a slot, ProjectManager's interactive load 0x4009dd8c(slot, const std::function *cb, a, b)
 *    (its two callers, the project menu's LOAD 0x401ab46a and 0x4009e0a8, pass a = 0, b = 1), is entered through
 *    slotchk112.S at its first instruction, before anything of the load is set up. mt_slotchk_load reads the slot's
 *    header sector and its stamp (MT_STAMP_SLOT), and asks mt_compatible (stamp.c). Compatible, empty, unstamped, the
 *    +Drive not up, a read that fails, a descriptor that does not check: stock's load goes on as before. Otherwise
 *    the load does not begin: the arguments are kept (the function cloned through its own manager) and stock's own
 *    ConfirmWindow (0x40112d0e, opened as csrc/safemode/question.c opens SAFE MODE's) asks
 *        MADE WITH <NAME> <VER>
 *        OPEN READ-ONLY? Y/N
 *    YES: the slot is marked read-only for this session, and at the next UI pass (mt_slotchk_poll, not inside the
 *    window's own key handling) stock's load runs with the kept arguments, the check passed over once. NO: nothing
 *    loads; the menu stays where it was.
 * 2. A read-only slot: stock's MmcFs::isWriteProtected 0x4012d888(fs, slot) answers 1 for it (slotchk112.S), so
 *    every stock writer of that slot refuses as for a slot protected by stock (SAVE and SAVE ALL show stock's own
 *    "WRITE PROTECTED"; the slot writer 0x40040190 reaches MmcFs's write 0x4012ee4c, which tests the same); SAVE AS
 *    to another slot is a write of that slot, and goes on. The set lives in RAM: a power-on clears it. */

#include "slotchk.h"

typedef mt_u32 u32;
typedef mt_u8 u8;
#define D_ __attribute__((section(".data")))

#define BLK_READ     ((int (*)(u32, u32, void *))0x4012C87Au)              /* (sector, bytes, buf) -> 0 ok */
#define BLK_READY    (*(volatile u32 *)0x4461C68Cu)
#define BLK_SECTORS  (*(volatile u32 *)0x4461C6B0u)
#define PM_LOAD      ((u32 (*)(u32, void *, u32, u32))0x4009DD8Cu)         /* ProjectManager's interactive load */
#define Q_NEW        ((u32 (*)(u32))0x40120544u)                                /* operator new */
#define Q_STR        ((void (*)(void *, const char *, void *))0x401CEAB8u)      /* std::string(const char *, alloc) */
#define Q_STR_FREE   ((void (*)(void *))0x401CD008u)                            /* ~std::string */
#define Q_FN_FREE    ((void (*)(void *))0x40188366u)                            /* ~std::function */
#define Q_WINDOW     ((void (*)(void *, void *, void *, void *, int))0x40112D0Eu)   /* ConfirmWindow::ConfirmWindow */
#define Q_OPEN       ((void (*)(void *, void *, int))0x4011CB9Eu)               /* View::open(child shared_ptr, 0) */
#define Q_COUNT_FREE ((void (*)(void *))0x401883ACu)                            /* ~__shared_count */
#define Q_MAIN_VIEW  0x44648980u                                                /* MainScreenView's shared_ptr */
#define Q_BLOCK_VT   0x401DD7E4u                                                /* _Sp_counted_ptr_inplace<ConfirmWindow> */
#define Q_BYTES      0x8Cu

extern int mt_me(struct mt_self *s);            /* the build's identity (Wishes: csrc/mtdata/slotchk_wishes.c) */

u32 mt_ro_bits[MT_RO_WORDS] D_ = {0};           /* the session's read-only slots (slotchk112.S reads them) */
u32 mt_sc_state D_ = 0;                         /* 0 idle, 1 asked, 2 YES (the load at the next pass), 3 NO */
u32 mt_sc_bypass D_ = 0;                        /* our own call of the load: not checked again */
u32 mt_sc_slot D_ = 0, mt_sc_why D_ = 0;        /* the slot asked about, mt_compatible's answer */
u32 mt_sc_checks D_ = 0, mt_sc_asks D_ = 0, mt_sc_yes D_ = 0, mt_sc_no D_ = 0, mt_sc_loads D_ = 0;
u32 mt_sc_skips D_ = 0;                         /* loads let through unchecked (no +Drive, a read failed, ...) */
u32 mt_ro_refusals D_ = 0;                      /* isWriteProtected answered 1 for a read-only slot (slotchk112.S) */
char mt_sc_line[MT_QLINE] D_ = {0};             /* the question's first line, as asked */
static u32 kept_fn[4] D_ = {0, 0, 0, 0};        /* the cloned std::function: 8 bytes of functor, manager, invoker */
static u32 kept_a D_ = 0, kept_b D_ = 0;
static u8 head[512] __attribute__((aligned(16)));            /* BSS: stock's DMA fills them, never the image */
static u8 stamp[512] __attribute__((aligned(16)));

static int ram_ok(u32 a)
{
    return a >= 0x40000000u && a < 0x48000000u && !(a & 3u);
}

typedef int (*fn_manager)(u32 *dest, const u32 *src, int op);

static void fn_clone(u32 *dst, const u32 *src)
{
    dst[0] = dst[1] = dst[2] = dst[3] = 0;
    if (src && src[2]) {
        ((fn_manager)src[2])(dst, src, 2);      /* __clone_functor, as std::function's copy does */
        dst[2] = src[2];
        dst[3] = src[3];
    }
}

static void fn_drop(u32 *f)
{
    if (f[2])
        ((fn_manager)f[2])(f, f, 3);            /* __destroy_functor */
    f[0] = f[1] = f[2] = f[3] = 0;
}

static void answer(void *functor, u32 yes)      /* the window's std::function's invoker */
{
    (void)functor;
    if (mt_sc_state != 1u)
        return;
    if (yes & 0xFFu) {
        mt_ro_mark(mt_ro_bits, mt_sc_slot);
        mt_sc_yes++;
        mt_sc_state = 2;
    } else {
        mt_sc_no++;
        mt_sc_state = 3;
    }
}

static int manage(u32 *dest, const u32 *src, int op)    /* its manager: an empty functor kept in place */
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

/* -> 1 when the window is up */
static int ask(const u8 *last)
{
    u32 main_view = *(volatile u32 *)Q_MAIN_VIEW;
    if (!ram_ok(main_view))
        return 0;
    u32 *blk = (u32 *)Q_NEW(Q_BYTES);
    if (!ram_ok((u32)blk))
        return 0;
    blk[0] = Q_BLOCK_VT;
    blk[1] = 1;
    blk[2] = 1;
    blk[3] = (u32)blk + 16u;
    char alloc = 0;
    u32 s1 = 0, s2 = 0, fn[4];                 /* (set a word at a time: no memcpy in the chunk) */
    fn[0] = 0;
    fn[1] = 0;
    fn[2] = (u32)manage;
    fn[3] = (u32)answer;
    mt_slot_line(last, mt_sc_line);
    Q_STR(&s1, mt_sc_line, &alloc);
    Q_STR(&s2, "OPEN READ-ONLY? Y/N", &alloc);
    Q_WINDOW(blk + 4, &s1, &s2, fn, 0);
    Q_STR_FREE(&s2);
    Q_STR_FREE(&s1);
    Q_FN_FREE(fn);
    u32 sp[2];                                  /* shared_ptr<View>: ConfirmWindow's View is at +0 */
    sp[0] = (u32)blk + 16u;
    sp[1] = (u32)blk;
    mt_sc_state = 1;
    Q_OPEN((void *)main_view, sp, 0);
    Q_COUNT_FREE(&sp[1]);
    return 1;
}

/* slotchk112.S, at the load's entry: ARGS -> slot, cb, a, b. -> 1 the load goes on, 0 it does not begin */
u32 mt_slotchk_load(const u32 *args)
{
    struct mt_self me;
    u8 last[MT_ID_BODY];
    u32 slot = args[0], sec = mt_slot_sector(slot);

    if (mt_sc_bypass)
        return 1;                               /* our own call, after YES */
    if (mt_sc_state != 0u)
        return 0;                               /* a question about a load is up or its load pending: not twice */
    mt_sc_checks++;
    if (!sec || slot >= 128u || !BLK_READY || BLK_SECTORS <= MT_STAMP_SLOT(slot) || mt_me(&me) != 0
        || BLK_READ(sec, 512u, head) != 0) {
        mt_sc_skips++;                          /* fail open: as stock */
        return 1;
    }
    int stamped = BLK_READ(MT_STAMP_SLOT(slot), 512u, stamp) == 0;
    int why = mt_slot_verdict(&me, head, stamped ? stamp : 0, last);
    if (why == MT_OK)
        return 1;
    fn_clone(kept_fn, (const u32 *)args[1]);
    kept_a = args[2];
    kept_b = args[3];
    mt_sc_slot = slot;
    mt_sc_why = (u32)why;
    if (!ask(last)) {
        fn_drop(kept_fn);
        mt_sc_skips++;
        return 1;                               /* no window (no main view, no memory): as stock */
    }
    mt_sc_asks++;
    return 0;
}

/* the build's UI loop, every pass: the load after YES, outside the window's own key handling */
void mt_slotchk_poll(void)
{
    if (mt_sc_state == 2u) {
        mt_sc_state = 0;
        mt_sc_bypass = 1;
        PM_LOAD(mt_sc_slot, kept_fn, kept_a, kept_b);
        mt_sc_bypass = 0;
        mt_sc_loads++;
        fn_drop(kept_fn);
    } else if (mt_sc_state == 3u) {
        mt_sc_state = 0;
        fn_drop(kept_fn);
    }
}
