/* Multitone's boot progress bar, shared by its two halves and the guest (the User, 2026-11-25: "info of what is
 * booting, the name of the firmware and a progress bar (the progress is shared between phase 1 and 2... so wishes
 * continues where multitone left the progress bar (they agree on a %age to split, like 25%)").
 *
 *   stage 1, the decision point (stage1.c)    the bar at the top, "MULTITONE 0.0.1", "SLOT n <the slot's name>"
 *                                             (2026-11-28), the bar from MT_PROG_START to MT_PROG_S1_END over the
 *                                             chain's steps; the record last, before the reset
 *   the kernel, before the guest's main       no panel link of its own (stock's panel UART is set up by MAIN OS's
 *   (kernel.c mt_init)                        boot routine, 0x400ceeb6): nothing drawn; the record's percent taken
 *                                             to its split when it boots the guest, wiped on every other boot
 *   the guest (Wishes, normal.c)              its decision point (sm_late): the bar at the record's late, its OWN name
 *                                             and "<version> <YYYY-MM-DD>" (guestbar.c, compiled in); its
 *                                             first UI pass (sm_poll): 100 %, then the record wiped
 *
 * The record: 64 B in the MBHO mark's spare half (MT_MARK + 0xC0, after stage 1's stamps at + 0x80..+ 0xB0; the
 * kernel's init wipes the mark's first 112 B only), CRC-checked (CRC-32, zlib's). The guest draws only with a valid
 * record AND the kernel's head saying it booted this firmware (a direct boot draws nothing new). */
#ifndef MT_PROGRESS_H
#define MT_PROGRESS_H

#include <stdint.h>
#include "mt.h"

#define MT_PROG_AT      (MT_MARK + 0xC0u)              /* 0x47F0FFC0 */
#define MT_PROG_UC      0x08000000u                    /* the DDR's uncached alias (a copyback data cache) */
#define MT_PROG_MAGIC   0x4D545047u                    /* 'MTPG' */
#define MT_PROG_VERSION 1u
/* The split by measured time (the User, 2026-11-25, "by measured time"; on the DN2, stage 1 s1d chaining Wishes mts2
 * from a v1 slot, each boot timed from the bootstrap's timer start: stage 1's decision point 1.52 s, its reset 2.23 s;
 * after the reset the guest's loader 1.37 s, its decision point 1.82 s, its first UI pass 5.33 s; 7.56 s in all).
 * Stage 1 draws from MT_PROG_START to MT_PROG_S1_END over its own steps; the record carries the guest's numbers
 * (split: where the guest starts, its loader; late: its decision point), so stage 1 tunes them and the guest bakes
 * none in.
 * "No stop" (the User, 2026-11-28: "always the progress bar at the top. no stop"): on the reset route the bootstrap
 * draws its own boot screen from our soft reset to the guest's decision point (it cannot be changed), so the bar the
 * guest draws there resumes at the percent stage 1 left on the glass (split = late = MT_PROG_S1_END): no jump, the
 * guest's stretch is MT_PROG_S1_END..100. MT_PROG_T_SPLIT and MT_PROG_T_LATE keep the measured shares for a route with
 * no bootstrap pass (nobs2, the early decision): with no logo between, the record may carry them again. */
#define MT_PROG_START   20u                            /* 1.52 / 7.56: stage 1's decision point */
#define MT_PROG_S1_END  30u                            /* 2.23 / 7.56: its reset */
#define MT_PROG_T_SPLIT 47u                            /* (2.23 + 1.37) / 7.56: the guest's loader (the kernel's half) */
#define MT_PROG_T_LATE  54u                            /* (2.23 + 1.82) / 7.56: the guest's decision point */
#define MT_PROG_SPLIT   MT_PROG_S1_END                 /* the reset route: the bar resumes where stage 1 left it */
#define MT_PROG_LATE    MT_PROG_S1_END
#define MT_PROG_NAME    24u

struct mt_prog {                                       /* 64 B */
    uint32_t magic, version;
    uint32_t pct;                                      /* reached, 0..100 */
    uint32_t split;                                    /* where the guest starts (the kernel takes pct to it) */
    uint32_t late;                                     /* the guest's decision point */
    char name[MT_PROG_NAME];                           /* NUL-terminated */
    uint32_t spare[4];
    uint32_t crc;                                      /* CRC-32 of the 60 bytes before it */
};

/* The guest's stretch, from its decision point (the record's `late`, or its percent if more) to its first UI pass
 * (100 %), in per mille of that stretch (guestbar.c; Wishes only, stage 1 never reads these). Set from the emulator's
 * instruction counts of this Wishes guest booted by stage 1 (2026-12-02, scripts/emu_guest_long.py --mode guest2x;
 * docs/design/multitone/multiboot.md, "The guest's bar"):
 *   the DSP program read or decoded (by bytes), the upload done: the first boot of a build decodes it (a blank copy:
 *     decision point to the program in 287.8 M, the upload done 306.9 M, of 577.8 M), every later boot reads the
 *     +Drive's copy (18.9 M and 38.0 M of 308.9 M);
 *   then the same 270.9 M on both (MT_PROG_P_*, per mille of what is left after the upload): stock's depack of the
 *     default project (0x400cf160, 45.1 M), its five format steps (0x400e2830: from 45.2, 60.5, 75.8, 91.2, 116.8 M),
 *     its 275 items read (patterns, kits, songs, settings: 141.9..238.4 M) and stored (239.1..259.1 M), the UI task's
 *     start, its first UI pass 270.9 M.
 * guestbar.c's mt_bar_t stamps the unit's own times at four of these points, to tune them. */
#define MT_PROG_G_DSP     498u                         /* decoded: the program in */
#define MT_PROG_G_UPLOAD  531u                         /* ... the upload done */
#define MT_PROG_G_RDSP     61u                         /* read from the +Drive's copy: the program in */
#define MT_PROG_G_RUPLOAD 123u                         /* ... the upload done */
#define MT_PROG_P_DEPACK  166u                         /* after the upload: the default project depacked */
#define MT_PROG_P_FMT2    223u                         /* its format steps 2..5 begin */
#define MT_PROG_P_FMT3    280u
#define MT_PROG_P_FMT4    337u
#define MT_PROG_P_FMT5    431u
#define MT_PROG_P_LOAD0   524u                         /* its items read: the first .. the last */
#define MT_PROG_P_LOAD1   880u
#define MT_PROG_P_SAVE0   883u                         /* ... stored: the first .. the last */
#define MT_PROG_P_SAVE1   956u
#define MT_PROG_N_ITEMS   275u                         /* items read, and stored, on a boot */
#define MT_NAME_MAGIC    0x4D544E4Du                   /* 'MTNM': a build's name for Multitone's slot list */
#define MT_GLINES_MAGIC  0x4D54474Cu                   /* 'MTGL': a guest's own boot lines (guestbar.c, 2026-11-28) */

/* msg.c */
uint32_t mt_prog_crc(const void *p, uint32_t n);
void mt_prog_put(uintptr_t at, const char *name, uint32_t pct);       /* write a record at AT (its address or alias) */
int mt_prog_get(uintptr_t at, struct mt_prog *out);                    /* 0: valid */
void mt_prog_wipe(uintptr_t at);
void mt_prog_kernel(uint32_t booting);              /* kernel.c mt_init, caches off or write-through: plain address */
void mt_prog_guest(uint32_t at_ui);                 /* the guest: 0 its decision point, 1 its first UI pass */

/* guestbar.c (Wishes only) */
void mt_prog_step(uint32_t m);                      /* the bar to M per mille of the guest's stretch */
void mt_prog_decode(void);                          /* lzma7.c: the DSP program is decoded (no copy read) */
void mt_prog_dsp(uint32_t done, uint32_t total);    /* the DSP program: DONE of TOTAL bytes */
void mt_prog_uploaded(void);                        /* dn7_late, after the upload */
void mt_prog_at(uint32_t k);                        /* guestbar.S: stock's boot reached point K (1..5) */
void mt_prog_item(uint32_t saved);                  /* csrc/wishes/item.c: an item read (0) or stored (1) */

#endif
