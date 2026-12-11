/* Multitone around our soft resets (docs/research/coldfire/guest-hang-2026-11-27.md), shared by stage 1, Wishes' page
 * chunk and SAFE MODE's kernel chunk:
 *
 *   mt1_panel_quiet  (msg.c) before EVERY write of RCR SOFTRST (0xEC090000) of ours: the panel link quiet, so the
 *                    reset never cuts a panel command (the panel controller is not reset by SOFTRST and would parse
 *                    the bytes after the cut off by the bytes it lost, until a power cycle). Stock's own reset
 *                    (0x40005608) waits the same way (0x400023f6); ours is bounded. Returns with interrupts masked.
 *                    scripts/check_panel_quiet.py holds every RCR write in csrc/ to it.
 *   mt_guest_booted  the Multitone kernel booted this firmware this boot (its head at MT_LOAD, its state "booted"):
 *                    the test of guestrx.c's booted_as_guest(), with the state pointer held inside the kernel's RAM.
 *                    ALIAS: MT_PROG_UC once the data cache is on (copyback), 0 before (SAFE MODE's kernel init). */
#ifndef MT_GUEST_H
#define MT_GUEST_H

#include <stdint.h>
#include "mt.h"

void mt1_panel_quiet(void);

/* msg.c's record of the last mt1_panel_quiet: calls, polls of the last call, how it ended (1 quiet, 2 timed out) */
struct mt1_quiet {
    volatile uint32_t calls, polls, end;
};
extern struct mt1_quiet mt1_quiet;
enum { MT1_QUIET_NONE = 0, MT1_QUIET_OK = 1, MT1_QUIET_TIMEOUT = 2 };

static inline int mt_guest_booted(uint32_t alias)
{
    const volatile struct mt_head *hd = (const volatile struct mt_head *)(MT_LOAD + alias);
    uint32_t st = (uint32_t)hd->state;
    return hd->magic == MT_MAGIC_HEAD && st >= MT_LOAD && st < MT_MARK
        && ((const volatile struct mt_state *)(st + alias))->why == MT_WHY_BOOTED;
}

#endif
