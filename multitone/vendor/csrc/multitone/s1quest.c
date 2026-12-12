/* Stage 1's LOAD / NEW question on stock 1.12's screen (2026-11-29, the User: "keep the question, show it cleanly").
 *
 * The question itself is boot112.c's (shared with Wishes, byte for byte): mt112_poll opens stock's ConfirmWindow over
 * MainScreenView and returns 1 on every pass while it is up. Wishes turns that 1 into stock's dirty byte (page.c:
 * SET_DIRTY), so the window is drawn again each pass. Stage 1's mt1_poll returned the 1 as the redraw test's answer
 * without the byte: stock's UI loop (0x4002e46c) then takes the other buffer and pushes it, but its draw 0x4011d60a
 * draws only when the byte (screen + 32) is set, so every pass put an UNDRAWN buffer on the glass: the two last frames
 * alternated (the flashing top row, pages over each other; page.c's RECORDER note of v0.15..v0.19 is the same
 * mechanism). The window being modal (YES / NO only), every other key did nothing.
 *
 * Here, for stage 1 only:
 *   - the question waits for stock's UI to be up and idle on its main page: MainScreenView this screen's, the
 *     screen's view list unchanged from pass to pass (a page still being built changes it) with no screen saver on
 *     top, and stock's redraw test answering "nothing to draw", all for IDLE_TICKS panel ticks in a row (stock has
 *     drawn its page and has nothing pending), over at least IDLE_PASSES passes. If that never happens, the question still opens after
 *     LATE_TICKS of passes with MainScreenView this screen's (a hold with no question would leave only stock's own
 *     PROJECT menu to release it);
 *   - the screen is marked dirty ONCE when the window opens (mt112_asked 0 -> 1) and once when it closes (1 -> 2 YES
 *     or 3 NO; the window's own close draws too), never on the passes in between: then stock's own isDirty decides,
 *     as for its own questions (SAVE ...?).
 * mt112_poll still runs every pass once the question may open (the hold's release by stock's LOAD / NEW, the stamps). */
#include "../mtdata/boot.h"
#include "s1.h"

typedef uint32_t u32;

#define SET_DIRTY   ((void (*)(void *))0x4011D5DEu)  /* stock: screen + 32 = 1 (the draw 0x4011d60a reads it) */
#define TICK        (*(volatile u32 *)0x466768B0u)  /* stock's panel tick, 0..4095 (wraps), 121 a second */
#define TICK_MASK   0xFFFu
#define MAIN_VIEW   0x44648980u                      /* MainScreenView's shared_ptr (boot112.c Q_MAIN_VIEW) */
#define LIST_WALK   32                               /* views looked at, at most (7 at rest on the main page) */
#define SAVER_VT    0x40205C94u                      /* TimeoutView, the screen saver's black view (page.c) */
#define IDLE_TICKS  30u                              /* ~0.25 s of a quiet main page */
#define IDLE_PASSES 3u
#define LATE_TICKS  1210u                            /* ~10 s: the question opens anyway */

#define D_ __attribute__((section(".data")))
volatile u32 mt1_q_idle D_ = 0;                      /* ticks the main page has been quiet (the checks read them) */
volatile u32 mt1_q_passes D_ = 0;                    /* quiet passes in a row */
volatile u32 mt1_q_up D_ = 0;                        /* ticks since MainScreenView was first this screen's */
volatile u32 mt1_q_dirty D_ = 0;                     /* screens marked dirty here (open + close) */
volatile u32 mt1_q_late D_ = 0;                      /* 1: opened by LATE_TICKS, not by a quiet main page */
static volatile u32 tick_at D_ = 0, ticking D_ = 0, asked_seen D_ = 0, list_count D_ = 0, list_top D_ = 0;

static int ram_ok(u32 a)
{
    return a >= 0x40000000u && a < 0x48000000u && !(a & 3u);
}

/* MainScreenView is this screen's (MINE), and its view list is the same as on the last pass and has no screen saver
 * on top: -> 1. The list as stock's draw 0x4011d60a walks it (the first node at +28, the end at +20, the view at
 * node + 8, the next node at node + 0); at rest on stock's main page it holds several views (the page's own), so
 * "settled" is: the same views as the pass before (count and the top one), the top one not TimeoutView. */
static int page_settled(void *screen, u32 *mine)
{
    u32 s = (u32)screen, mv = *(volatile u32 *)MAIN_VIEW, end, n, top = 0, count;
    int same;

    *mine = ram_ok(mv) && *(volatile u32 *)(mv + 44u) == s;
    if (!*mine)
        return 0;
    end = s + 20u;
    n = *(volatile u32 *)(s + 28u);
    for (count = 0; count < LIST_WALK && n != end; count++) {
        if (!ram_ok(n))
            return 0;
        top = *(volatile u32 *)(n + 8u);
        n = *(volatile u32 *)n;
    }
    same = n == end && count == list_count && top == list_top;
    list_count = count;
    list_top = top;
    return same && count && ram_ok(top) && *(volatile u32 *)top != SAVER_VT;
}

/* the question may open on this pass: stock's main page up and quiet (IDLE_TICKS, IDLE_PASSES), or LATE_TICKS */
static int ready(void *screen, int dirty)
{
    u32 mine, now = TICK & TICK_MASK, dt = ticking ? (now - tick_at) & TICK_MASK : 0u;
    int settled = page_settled(screen, &mine);

    tick_at = now;
    ticking = 1;
    if (!mine) {
        mt1_q_idle = mt1_q_passes = mt1_q_up = 0;
        return 0;
    }
    mt1_q_up += dt;
    if (settled && !dirty) {
        mt1_q_idle += dt;
        mt1_q_passes++;
    } else
        mt1_q_idle = mt1_q_passes = 0;
    if (mt1_q_idle >= IDLE_TICKS && mt1_q_passes >= IDLE_PASSES)
        return 1;
    if (mt1_q_up >= LATE_TICKS) {
        mt1_q_late = 1;
        return 1;
    }
    return 0;
}

/* from mt1_poll on a member boot, R stock's own isDirty answer -> the redraw test's answer */
int mt1_quest_poll(void *screen, int r)
{
    if (mt112_armed && !mt112_asked && !ready(screen, r & 0xFF))
        return r;                                   /* not yet: stock's page as it is, nothing of ours */
    mt112_poll(screen);                             /* (its 1 "the window is up" is not a redraw: see above) */
    if (mt112_asked != asked_seen) {                /* opened, answered (or a new hold): one redraw, the byte set */
        asked_seen = mt112_asked;
        mt1_q_dirty++;
        SET_DIRTY(screen);
        return 1;
    }
    return r;
}
