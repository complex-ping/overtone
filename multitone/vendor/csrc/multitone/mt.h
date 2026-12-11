/* Multitone's TEST kernel (docs/design/multitone/multiboot.md 1.4, "Stage 2b"): the after-reset half of the handover, in C.
 * EMULATOR ONLY: never built into a firmware, never shipped (scripts/emu_multitone_p3.py compiles it at run time).
 *
 *   window    MT_WIN..MT_WIN_END: the RAM no firmware may use (the registry's reserved range). The host staged the
 *             guest there before its soft reset: the unpacked MAIN OS image, then the guest's container bytes the
 *             guest's own code reads (its header and section table, section 7, section 8).
 *   kernel    MT_LOAD: this code and its state. It lives in the window, not in SAFE MODE's SM_RAM, because R1 (the
 *             flash read redirect) runs during the whole guest boot, and a guest's own loader writes SM_RAM (Wishes
 *             puts its SAFE MODE chunk at 0x476F8100).
 *   mark      MT_MARK: MBHO, written by the host just before its soft reset; read and wiped at every boot. */
#ifndef MT_H
#define MT_H

#include <stdint.h>

#define MT_WIN        0x47800000u
#define MT_LOAD       0x47F00000u             /* the kernel (code, data) */
#define MT_WIN_END    0x47EF0000u             /* staged data stays below Multitone's services (2026-12-10, 1.1:
                                                csrc/mtdata/services.h MT_SV_AT, 64 KiB below the kernel) */
#define MT_MARK       0x47F0FF00u             /* the MBHO mark (256 B) */
#define MT_TOP        0x47F10000u             /* the kernel's RAM ends here; above: the start-up stack (SP 0x48000000) */

#define MT_MAGIC_MARK 0x4D42484Fu             /* 'MBHO' */
#define MT_MAGIC_HEAD 0x4D544B54u             /* 'MTKT': the TEST kernel */
#define MT_VERSION    1u
#define MT_SLOTS      63u
#define MT_RANGES     4u

#define MT_IMAGE      0x40000400u             /* MAIN OS's image base (every stock version) */
#define MT_IMG_MIN    0x00100000u
#define MT_CONT_LO    0x00080000u             /* the OS container in the SPI NOR: header at 0x80000 */
#define MT_CONT_HI    0x00400000u             /* ... below the first COKi probe */
#define MT_COKI       0x434F4B69u             /* 'COKi' */

/* why the kernel did not boot the guest (mt_state.why); 0 = no mark, a normal host boot */
enum {
    MT_WHY_NONE = 0, MT_WHY_BOOTED = 1, MT_WHY_MAGIC = 2, MT_WHY_CRC = 3, MT_WHY_BUILD = 4, MT_WHY_SLOT = 5,
    MT_WHY_IMG_RANGE = 6, MT_WHY_IMG_CRC = 7, MT_WHY_RANGES = 8, MT_WHY_RANGE_CRC = 9, MT_WHY_ENTRY = 10,
    MT_WHY_BASE = 11, MT_WHY_SITE = 12, MT_WHY_VERSION = 13
};

struct mt_range {                             /* a part of the guest's container, staged */
    uint32_t nor_off, len, addr, crc;
};

/* the mark: 112 B */
struct mt_mark {
    uint32_t magic, version, build, slot, base;          /* base: the guest's stock version, 0x0111 / 0x0112 */
    uint32_t img_addr, img_len, img_crc;                 /* the unpacked MAIN OS image in the window */
    uint32_t nranges;
    struct mt_range r[MT_RANGES];
    uint32_t spare[2];                                   /* spare[0]: why stage 1 took the reset route (MT_NOBS_*) */
    uint32_t crc;                                        /* CRC-32 of everything before it */
};

/* the chain's route (mt_state.route; nobs.c, docs/design/multitone/multitone-nobs.md) and why the route without the reset
 * was not taken (mt_state.route_why) */
enum { MT_ROUTE_NONE = 0, MT_ROUTE_RESET = 1, MT_ROUTE_NOBS = 2 };
enum {
    MT_NOBS_TAKEN = 0, MT_NOBS_OFF = 1, MT_NOBS_BASE = 2, MT_NOBS_STARTUP = 3, MT_NOBS_CHECK = 4, MT_NOBS_EDMA = 5,
    MT_NOBS_UART = 6
};

/* the kernel's state, in its .data (the harness and the unit's PEEK read it) */
struct mt_state {
    volatile uint32_t why, base, slot;
    volatile uint32_t staged_reads, pass_reads, refused_reads, coki_masked;
    volatile uint32_t flags_in, flags_out;
    uint32_t nranges;
    struct mt_range r[MT_RANGES];
    volatile uint32_t route, route_why;                  /* MT_ROUTE_*, MT_NOBS_* (the route this boot took) */
};

struct mt_head {                              /* at MT_LOAD: the build fills build */
    uint32_t magic, build;
    struct mt_state *state;
    uint32_t spare;                           /* capabilities: MT_HEAD_EARLY */
};

/* mt_head.spare bit 0: this stage 1 decides early (nobs2 B2, MT1_EARLY; set since 2026-11-29): a guest's receiver
 * (guestrx.c ROUTE) may then set the root's MT1_ROOT_NOBS. 0 in every kernel before (ba801720 among them) */
#define MT_HEAD_EARLY 0x1u

#endif
