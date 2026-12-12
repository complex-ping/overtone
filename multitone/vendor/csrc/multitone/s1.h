/* Multitone stage 1 (docs/design/multitone/multiboot.md, "Stage 1 = stock 1.12 + the Multitone kernel only"): the +Drive
 * layout it reads and the state it leaves for PEEK. Stock Digitone II OS 1.12 addresses.
 *
 * +Drive, Multitone's own range (approved 2026-11-24): sectors 0x4D8000..0x5D7FFF, 64 parts of 8 MiB (0x4000
 * sectors). Part 0 is the root (sector 0x4D8000: the record); parts 1..63 are the slots. A slot's first sector is its
 * header; the guest's OS container (from its ELE3 magic, as it sits in the SPI NOR at 0x80000) follows from the next
 * sector. The receiver (7D 03) writes a slot's container first and its header last, so a slot whose write broke off
 * has no valid header. */
#ifndef MT_S1_H
#define MT_S1_H

#include <stdint.h>
#include "mt.h"

#define MT1_DRV_BASE     0x4D8000u           /* the root's sector */
#define MT1_DRV_PART     0x4000u             /* sectors per part (8 MiB) */
#define MT1_DRV_END      0x5D8000u
#define MT1_SLOT_SECTOR(n) (MT1_DRV_BASE + (uint32_t)(n) * MT1_DRV_PART)

#define MT1_MAGIC_ROOT   0x4D54524Fu         /* 'MTRO' */
#define MT1_MAGIC_SLOT   0x4D54534Cu         /* 'MTSL' */
#define MT1_VERSION      1u
#define MT1_TRIES_MAX    2u                  /* boots of a pick without a healthy report; then recovery */

/* the window's two parts (mt.h MT_WIN..MT_WIN_END): the unpacked MAIN OS, then the guest's container */
#define MT1_IMG_AT       MT_WIN              /* 0x47800000 */
#define MT1_IMG_MAX      0x00400000u         /* 4 MiB (stock 1.12 3,196,288 B; Wishes v0.71.1 3,753,168 B) */
#define MT1_CONT_AT      (MT_WIN + MT1_IMG_MAX)   /* 0x47C00000 */
#define MT1_CONT_MAX     (MT_WIN_END - MT1_CONT_AT) /* 3 MiB - 64 KiB, below the services (1.1; 3 MiB until 1.0.2) */
#define MT1_UC           0x08000000u         /* the uncached alias of the DDR (the data cache is copyback) */

/* the root: the first 32 B of its sector */
struct mt1_root {
    uint32_t magic, version;
    uint32_t pick;                           /* the slot booted when no key is held: 0 = none (stock goes on) */
    uint32_t pending;                        /* 1: the pick was chained and has not reported healthy since */
    uint32_t tries;                          /* chained boots of the pick without a healthy report */
    uint32_t last_why;                       /* why the last boot did what it did (MT1_WHY_*) */
    uint32_t spare;                          /* flags: MT1_ROOT_NOBS (the writers keep it as they read it) */
    uint32_t crc;                            /* CRC-32 of the 28 bytes before it */
};

#define MT1_ROOT_GONE    0x2u                /* root.spare bit 1: the pick was FORGotten (erase-split2.md 3.3): the next
                                                power-on shows the PLAY list (SLOT EMPTY, PICK WHAT TO BOOT); cleared
                                                by the list's end and by a PICK */
#define MT1_ROOT_NOBS    0x1u                /* root.spare bit 0: chain without the reset when the guest allows it
                                                (nobs.c, docs/design/multitone/multitone-nobs.md); clear: the reset route */

/* a slot's header: the first 64 B of its first sector */
struct mt1_slot {
    uint32_t magic, version;
    uint32_t base;                           /* the guest's stock version: 0x0112 (stage 1a: the only one) */
    uint32_t cont_len, cont_crc;             /* the container's bytes (from its ELE3 magic) and their CRC-32 */
    uint32_t flags;                          /* bit 0: the guest reports healthy itself (a Multitone guest) */
    char name[32];
    uint32_t spare;
    uint32_t crc;                            /* CRC-32 of the 60 bytes before it */
};

/* Multitone's own version (the User, 2026-11-28), and its build date: the source commit's (MT1_DATE, YYYY-MM-DD, set
 * by scripts/gen_multitone_code.py and recorded in multitone_code.json, so a rebuild stays byte for byte). Stage 1's
 * boot frame shows "MULTITONE" and "MT1_RELEASE MT1_DATE" (stage1.c show_s1). */
#define MT1_RELEASE      "1.1.0"

/* a slot's header in format v2 (docs/design/multitone/multiboot.md, "Stage 1 speed, round 2"): the first 128 B of its first
 * sector; the first 56 B as v1's (magic, version, base, len, crc, flags, name). The payload after the header sector:
 *   offset 0                    the unpacked MAIN OS image (img_len bytes, as stage 1 v1 unpacks it; the page or
 *                               mt_cli.py unpacks it with depack.S's bounds), zeros to the next 512-byte boundary;
 *   MT1_V2_RNG(img_len)         the container's ranges the guest reads (every byte of the container but section 3's
 *                               stored bytes: its header and table, sections 2, 4, 5, 7, 8 as they sit), one after
 *                               the other, each padded with zeros to a multiple of 4.
 * len and crc are the whole payload's (what the receiver writes and reads back); img_crc and each range's crc are what
 * stage 1 checks and hands the kernel in the mark. A range's off is its offset in the container (from its ELE3
 * magic; the SPI NOR keeps it at MT_CONT_LO + off). */
#define MT1_VERSION2     2u
#define MT1_RANGES       MT_RANGES
#define MT1_V2_RNG(img_len) (((img_len) + 511u) & ~511u)
#define MT1_V2_ROOM      (MT1_CONT_MAX - 512u)      /* the ranges' bytes, staged at MT1_CONT_AT (as v1's container) */

struct mt1_rng {
    uint32_t off, len, crc;
};

struct mt1_slot2 {
    uint32_t magic, version;                 /* MT1_MAGIC_SLOT, MT1_VERSION2 */
    uint32_t base;                           /* 0x0112 */
    uint32_t len, crc;                       /* the payload (image, padding, ranges) and its CRC-32 */
    uint32_t flags;
    char name[32];
    uint32_t img_len, img_crc;               /* the unpacked MAIN OS at the payload's start */
    uint32_t nranges;                        /* 1..MT1_RANGES */
    struct mt1_rng r[MT1_RANGES];
    uint32_t spare[2];
    uint32_t crc2;                           /* CRC-32 of the 124 bytes before it */
};

/* a v2 header's fields (its CRC apart) checked against IMG_MAX and V2_ROOM -> the ranges' staged bytes (each padded
 * to 4), or 0 when anything is out of bounds: the image at most IMG_MAX and at least MT_IMG_MIN; 1..MT1_RANGES ranges,
 * the first at the container's start (its ELE3 header), each non-empty, in order, not overlapping, inside the
 * container's NOR span; the ranges inside V2_ROOM; len exactly the image part and the ranges. */
static inline uint32_t mt1_slot2_fit(const struct mt1_slot2 *h, uint32_t img_max, uint32_t v2_room)
{
    if (h->base != 0x0112u || h->img_len < MT_IMG_MIN || h->img_len > img_max)
        return 0;
    if (h->nranges == 0 || h->nranges > MT1_RANGES || h->r[0].off != 0)
        return 0;
    uint32_t total = 0, next = 0;
    for (uint32_t k = 0; k < h->nranges; k++) {
        const struct mt1_rng *r = &h->r[k];
        if (r->len == 0 || r->off < next || r->len > MT_CONT_HI - MT_CONT_LO
            || r->off > MT_CONT_HI - MT_CONT_LO - r->len)
            return 0;
        next = r->off + r->len;
        uint32_t padded = (r->len + 3u) & ~3u;
        if (padded > v2_room - total)
            return 0;
        total += padded;
    }
    return h->len == MT1_V2_RNG(h->img_len) + total ? total : 0;
}


/* the same with stage 1's own limits (MT1_IMG_MAX, MT1_V2_ROOM): as stage 1 takes a slot. The receiver (guestrx.c)
 * refuses a BEGIN2 that fails it, stage 1 a slot (a guest's receiver: mt1_slot2_room_rt, the booting stage 1's).
 * MT1_KERNEL (stage 1's kernel chunk, scripts/gen_multitone_code.py; 2026-12-11, the chunk had no room for the kept
 * stamp): one copy, kernel.c's (MT1_KERNEL_DEFS), not one per file that uses it (stage1.c and guestrx.c, 172 B each);
 * every other build keeps it static inline. */
#if defined(MT1_KERNEL) && !defined(MT1_KERNEL_DEFS)
uint32_t mt1_slot2_room(const struct mt1_slot2 *h);
#else
#ifdef MT1_KERNEL
uint32_t mt1_slot2_room(const struct mt1_slot2 *h);
uint32_t mt1_slot2_room(const struct mt1_slot2 *h)
#else
static inline uint32_t mt1_slot2_room(const struct mt1_slot2 *h)
#endif
{
    return mt1_slot2_fit(h, MT1_IMG_MAX, MT1_V2_ROOM);
}
#endif

/* The guest-size limits of the stage 1 that booted this firmware (2026-12-12, stage 1 1.1.0; the User: a later change
 * of them needs only a new stage 1 and the web page, never a guest recompile): its services table's entry
 * MT1_SV_LIMITS, the record csrc/mtdata/services.h describes (struct mt_sv_limits; services.c's _Static_assert ties
 * these constants to it), when the table holds (magic 'MTSV', major 1, the entry inside it, its caps bit 0, the record
 * inside the chunk) and the record holds (magic 'MTLM', major 1, its size, its check word) and its values are under
 * MT1_LIM_CAP (a bound against nonsense; stage 1 itself places a slot with its own limits); else the values compiled
 * here, today's (a stage 1 1.0.x, which has no such entry; no stage 1; a broken table). Self-contained (no svstub.c),
 * for every member that vendors guestrx.c. */
#define MT1_SV_AT        0x47EF0000u         /* services.h MT_SV_AT */
#define MT1_SV_MAJOR     1u
#define MT1_SV_LIMITS    16u                 /* services.h MT_SV_LIMITS */
#define MT1_LIM_MAGIC    0x4D544C4Du         /* 'MTLM' */
#define MT1_LIM_MAJOR    1u
#define MT1_LIM_WORDS    16u
#define MT1_LIM_CAP      0x01000000u         /* 16 MiB: against nonsense, not the RAM (stage 1 has its own limits) */
struct mt1_lim {
    uint32_t img_max, v2_room, v1_room;
};

#ifndef MT1_KERNEL
static inline void mt1_lim_get(struct mt1_lim *l)
{
    const volatile uint32_t *t = (const volatile uint32_t *)MT1_SV_AT;
    const uint32_t rec = 4u * MT1_LIM_WORDS;
    l->img_max = MT1_IMG_MAX;
    l->v2_room = MT1_V2_ROOM;
    l->v1_room = MT1_CONT_MAX - 512u;
    uint32_t count = t[2], len = t[3];
    if (t[0] != 0x4D545356u || t[1] >> 16 != MT1_SV_MAJOR || count <= MT1_SV_LIMITS || count > 64u
        || len > 0x10000u || len < 24u + 8u * count + rec)
        return;
    uint32_t at = t[6u + 2u * MT1_SV_LIMITS], caps = t[7u + 2u * MT1_SV_LIMITS];
    if (!(caps & 1u) || (at & 3u) || at < MT1_SV_AT + 24u + 8u * count || at > MT1_SV_AT + len - rec)
        return;
    const volatile uint32_t *r = (const volatile uint32_t *)at;
    uint32_t x = 0;
    for (uint32_t k = 0; k < MT1_LIM_WORDS - 1u; k++)
        x ^= r[k];
    if (r[0] != MT1_LIM_MAGIC || r[1] >> 16 != MT1_LIM_MAJOR || r[2] != rec || r[MT1_LIM_WORDS - 1u] != ~x)
        return;
    uint32_t img = r[3], v2 = r[4], v1 = r[5];
    if (img < MT_IMG_MIN || img > MT1_LIM_CAP || v2 > MT1_LIM_CAP || v1 > MT1_LIM_CAP)
        return;
    l->img_max = img;
    l->v2_room = v2;
    l->v1_room = v1;
}

/* mt1_slot2_room with the booting stage 1's limits (a guest's receiver, guestrx.c) */
static inline uint32_t mt1_slot2_room_rt(const struct mt1_slot2 *h)
{
    struct mt1_lim l;
    mt1_lim_get(&l);
    return mt1_slot2_fit(h, l.img_max, l.v2_room);
}
#endif

/* what stage 1 did this boot (mt1_state.why, the root's last_why) */
enum {
    MT1_WHY_NOT_RUN = 0, MT1_WHY_CHAINED = 1, MT1_WHY_STOP = 2, MT1_WHY_PLAY = 3, MT1_WHY_NO_DRIVE = 4,
    MT1_WHY_NO_ROOT = 5, MT1_WHY_NO_PICK = 6, MT1_WHY_FALLBACK = 7, MT1_WHY_SLOT = 8, MT1_WHY_READ = 9,
    MT1_WHY_CONT_CRC = 10, MT1_WHY_CONT = 11, MT1_WHY_DEPACK = 12, MT1_WHY_ROOT_WRITE = 13,
    MT1_WHY_IMG_CRC = 14,                    /* v2: the stored image's CRC (a range's: MT1_WHY_CONT_CRC) */
    MT1_WHY_FMT_YES = 15,                    /* the format guard asked; YES: stock formats (or installs its factory
                                                content) this boot, nothing chained (fmtguard.c) */
    MT1_WHY_FMT_NO = 16                      /* the format guard asked; NO, no answer or the test question: the +Drive
                                                kept and off for this boot (MT_READY 0), nothing chained */
};

struct mt1_state {                           /* in the kernel's .data: PEEK reads it after a recovery boot */
    volatile uint32_t why, keys, pick, tries;
    volatile uint32_t t_start, t_read, t_depack, t_reset; /* DMA timer 0 (132 MHz) at each step (v2: t_depack =
                                                             the CRCs done; nothing is unpacked) */
    volatile uint32_t img_len, cont_len;     /* v2: cont_len = the ranges' staged bytes */
    volatile uint32_t fmt;                   /* the slot's format (1, 2) */
    volatile uint32_t route, route_why, t_nobs; /* the chain's route (MT_ROUTE_*), why not without the reset
                                                (MT_NOBS_*), DMA timer 0 when the jump without it began */
    /* 14 words; mt1_keep copies them to MT_MARK + 0x80 and 'MTS1' after them (+0x38), under the mark's 256 B */
};

/* nobs.c: the chain without the reset. -> only when it did not jump (MT_NOBS_*): stage 1 then takes the reset route */
uint32_t mt_nobs(const struct mt_mark *m, uint32_t root_flags);
void mt1_keep(void);                         /* stage1.c: mt1_state into the mark's spare half, through the alias */

/* stage1.c, shared with list.c */
int mt1_root_read(struct mt1_root *r);
int mt1_root_write(struct mt1_root *r);
uint32_t mt1_slot_get(uint32_t n, struct mt1_slot2 *h);   /* -> 1 or 2 (a valid header of that format), 0 */
const uint8_t *mt1_slot_sector(void);                      /* the header sector mt1_slot_get read last */
int mt1_drive_ok(void);

/* the PLAY list (list.c, menu.c; docs/design/multitone/multitone-list.md). mt1_late scans the slots at the decision point into
 * the table at the window's start; the fast menu (menu.c) shows it there and then. A firmware's pick writes the root
 * and is chained at once (its staging overwrites the table: the menu is done by then). */
#define MT1_LIST_AT      MT_WIN              /* the table (struct mt1_tab), 0x47800000 */
#define MT1_NAME         64u                 /* a row (list.c name_row): its line at 0 (MT1_ROW_COLS characters and a
                                                NUL), its note at MT1_LINE2 (the same; menu.c's bottom line, 2026-12-02) */
#define MT1_LINE2        32u
#define MT1_ROW_COLS     31u                 /* the small font's characters a row (menu.c: 4 px each from x 2) */

struct mt1_row {
    uint32_t slot;
    char name[MT1_NAME];
};

struct mt1_tab {
    uint32_t rows;                           /* valid slots; the list shows them, then 1.12 + MULTITONE */
    struct mt1_row row[MT_SLOTS - 1u];       /* slots 1..62, the ones a root may pick */
};

enum { MT1_L_IDLE = 0, MT1_L_SCANNED = 1 };

struct mt1_list {                            /* in the kernel's .data (the emulator's checks read it) */
    volatile uint32_t state, rows, root_ok, spare;
    struct mt1_root root;                    /* the root as the scan read it (root_ok) */
};

extern struct mt1_list mt1_list;
void mt1_list_scan(void);

/* the UI loop's redraw test in a stage-1 build (0x4002e464 -> jsr mt1_poll, s1member.c): stock's isDirty, then the
 * member's UI work (A1's question and stamps, A2's slot LOAD after its YES, the cells). No list: the PLAY menu runs at
 * the decision point (menu.c), and a pick there needs no save question (the shared-data plan 14.2). */
int mt1_poll(void *screen);
int mt1_quest_poll(void *screen, int r);     /* (s1quest.c) the LOAD / NEW question shown cleanly: R -> the answer */
/* the UI loop's draw of its screen in a stage-1 build (0x4002e4ca, `jsr 0x4011d60a` -> `jsr mt1_screen`, s1rx.c, 1.0.1):
 * stock's draw, then the debug chunk's overlay (the install's box, s1ipbox.c) */
void mt1_screen(void *screen, void *canvas);

/* stage 1 as a member of the shared data rule (s1member.c; the shared-data plan's section 14): the project stamp at
 * every project settings SAVE, the settings' record (link v1/v2, a cell DN2W) kept across LOAD and SAVE. Everything
 * here acts only when mt1_member says so: mt1_late sets it on every boot but STOP held (recovery is plain stock). */
struct mt1_mem {
    volatile uint32_t member;                /* 1: this boot is a member (not STOP); 0: plain stock */
    volatile uint32_t loads, saves, stamps, kept, skips;  /* settings LOADs, SAVEs, stamped, link kept as loaded,
                                                             saved without a link (no room / not valid) */
    volatile uint32_t rec_state;             /* MT1_R_* */
    volatile uint32_t rec_len, rec_ver;      /* the record in RAM (rec_state HAVE) */
    volatile uint32_t gen;                   /* bumped at every settings LOAD (a read in flight is dropped) */
    volatile uint32_t pend_seq, done_seq;    /* the cell to write: queued by a SAVE, written by the UI loop */
    volatile uint32_t cells_read, cells_written, cells_found, io_fails, lost;
    volatile uint32_t desc_ok;               /* the descriptor checks (mt_desc_self) */
    volatile uint32_t spare[2];
};
enum { MT1_R_NONE = 0, MT1_R_WANT = 1, MT1_R_HAVE = 2, MT1_R_BAD = 3 };
extern struct mt1_mem mt1_mem;
void mt1_member_boot(uint32_t keys);        /* mt1_late, every path where stock goes on (and STOP: member 0) */
void mt1_member_late(void);                 /* after mt1_late (s1hook.S): A1's boot check, never on STOP */
void mt1_member_poll(void);                 /* the UI loop (mt1_poll): the cell read after a LOAD, the write after a
                                               SAVE */

/* the format guard (fmtguard.c; docs/design/multitone/format-guard.md): at the decision point, before anything else
 * of mt1_late, stage 1 predicts whether stock is about to format the +Drive (sector 0 without 0xBEEFBACE; the
 * bootstrap's flags bit 4, FUNC + 3; a service-armed working-state record) or to write its factory content over the
 * User's slots (flags bit 1; the record's bit 0), and asks first. YES: stock does it, this boot, nothing chained. NO,
 * 60 s without a key, the poll bound: MT_READY cleared and flag bits 4 and 1 cleared (the +Drive untouched and off
 * for this boot). The boot task's state call (0x4002ED5E, stage 1 and every guest through the kernel's patch) goes
 * through mt_fg_state, which applies the same NO there when stock's own verdict is "format" or "factory" and this
 * boot has no YES (a guest never has one). STOP + NO held at power-on on a good +Drive: the test question (YES acts
 * as NO, nothing is formatted). */
enum { MT1_FG_NOHDR = 1u, MT1_FG_RESET = 2u, MT1_FG_SERVICE = 4u, MT1_FG_FACTORY = 8u, MT1_FG_DRILL = 16u };
enum { MT1_FG_ANS_NONE = 0, MT1_FG_ANS_FORMAT = 1, MT1_FG_ANS_NO = 2 };
enum {
    MT1_FG_END_NONE = 0, MT1_FG_END_YES = 1, MT1_FG_END_NO = 2, MT1_FG_END_TIMEOUT = 3, MT1_FG_END_HELD = 4,
    MT1_FG_END_SPIN = 5, MT1_FG_END_CLEAN = 6, MT1_FG_END_NOREADY = 7, MT1_FG_END_READFAIL = 8,
    MT1_FG_END_BIT6 = 9, MT1_FG_END_DRILL_YES = 10
};
#define MT1_FG_TIMEOUT_MS  60000u

struct mt1_fg {                              /* in the kernel's .data (the emulator's checks read it) */
    volatile uint32_t want;                  /* MT1_FG_* predicted at the decision point (0: nothing to ask) */
    volatile uint32_t answer;                /* MT1_FG_ANS_*: this boot's answer (a guest: always NONE) */
    volatile uint32_t end;                   /* MT1_FG_END_*: how the question ended, or why none was asked */
    volatile uint32_t late;                  /* mt_fg_state's last refusal: 1 << 31 | flags (low 16) << 8 | state */
    volatile uint32_t word0;                 /* sector 0's first word as stage 1 read it */
    volatile uint32_t rec;                   /* the working-state record's word +0x14 (0xFFFFFFFF: no valid record) */
    volatile uint32_t flags_in;              /* stock's flags word (0x40287A60) at the decision point */
    volatile uint32_t data;                  /* found on the +Drive: bit 0 Multitone's root, 1 a working-state bank,
                                                2 project slot 0's header */
    volatile uint32_t polls, presses, shows, deferred;
    volatile uint32_t t_open, t_release, t_end;   /* DMA timer 0 */
    volatile uint32_t calls, state;          /* mt_fg_state: its calls, stock's state at the last one (0, 1, 2) */
    volatile uint32_t guest;                 /* 1: the kernel booted a guest (set by its boot) */
};
extern struct mt1_fg mt1_fg;
uint32_t mt1_fg_guard(uint32_t keys2);       /* mt1_late's first step: -> 0 (nothing asked) or MT1_WHY_FMT_* */
uint32_t mt_fg_state(void *fs);              /* the boot task's state call, 0x4002ED5E (stage 1 and the guests) */

/* the fast menu (menu.c): the keys count after PLAY's release, a press once stable MT1_FM_DEBOUNCE_MS; no key for
 * MT1_FM_TIMEOUT_MS after the release (or PLAY held that long) ends it; MT1_FM_SPINS polls end it whatever the clock */
#define MT1_FM_DEBOUNCE_MS 20u
#define MT1_FM_TIMEOUT_MS  60000u
#define MT1_FM_NOTE_MS     300u              /* the bottom line (the cursor's note) once no press for this long */
#define MT1_FM_SPINS       0x40000000u

enum { MT1_FM_IDLE = 0, MT1_FM_HELD = 1, MT1_FM_OPEN = 2, MT1_FM_DONE = 3 };
enum { MT1_FM_END_NONE = 0, MT1_FM_END_SLOT = 1, MT1_FM_END_STOCK = 2, MT1_FM_END_NO = 3, MT1_FM_END_TIMEOUT = 4,
       MT1_FM_END_HELD = 5, MT1_FM_END_WRITE_FAIL = 6, MT1_FM_END_SPIN = 7 };

struct mt1_fm {                              /* in the kernel's .data (the emulator's checks read it) */
    volatile uint32_t state, end, rows, cursor;
    volatile uint32_t top, picked, wrote, cleared;
    volatile uint32_t polls, presses, moves, shows;
    volatile uint32_t pages, deferred;       /* pages sent; updates that waited for ring room */
    volatile uint32_t t_open, t_release, t_end;  /* DMA timer 0 */
};

extern struct mt1_fm mt1_fm;
extern uint32_t mt1_fm_gone;                 /* menu.c: 1 = the list opened for a removed pick (its own title) */
uint32_t mt1_menu(struct mt1_root *r);       /* -> the slot to chain (R: its root as written), or 0: stock goes on */

/* the boot messages (msg.c): up to MT1_MSG_LINES lines of MT1_MSG_COLS characters, one whole frame to the panel
 * through stock's own group sender, at the decision point */
#define MT1_MSG_COLS     21u
#define MT1_MSG_LINES    6u                  /* (the boot frame: 2 above the bar, 2 under it; FAILED
                                                TWICE: up to 6, no bar) */

struct mt1_msg {                             /* in the kernel's .data */
    volatile uint32_t shown;                 /* frames sent */
    volatile uint32_t t_cost;                /* DMA timer 0 ticks (132 MHz) the last frame took to compose and queue */
    volatile uint32_t bar;                   /* the bar's percent on the glass (0xFFFFFFFF: no bar) */
    volatile uint32_t bars;                  /* bar-only updates sent */
    volatile uint32_t guest;                 /* the guest's draws: bit 0 its decision point, bit 1 its first UI pass */
};

extern char mt1_txt_failed[], mt1_txt_stock[];                       /* (in .data: msg.c) */
extern uint8_t mt1_font[64][5];                                       /* msg.c: 0x20..0x5F, bit 0 the top row */
extern uint16_t mt1_font_s[64];                                       /* menu.c: the PLAY list's 3 x 5 font */
void mt1_show(const char *const *lines, uint32_t n);
void mt1_show_bar(const char *const *lines, uint32_t n, uint32_t pct);   /* the bar on top, the lines under it */
void mt1_bar(uint32_t pct);
void mt1_panel_quiet(void);                                           /* (guest.h) before our soft reset */
void mt1_name(char *out, const char *name, uint32_t slot);
void mt1_slot_lines(char *out3, char *out4, const char *name, uint32_t slot);  /* BOOTING SLOT n, NAME */
void mt_prog_guest_draw(const char *const *lines, uint32_t at_ui);    /* the guest's frame (guestbar.c) */

/* --- the early decision (nobs2 stage B2; docs/design/multitone/nobs2.md section 9; s1early.c) ------------------------
 * Stage 1 decides at the platform loader's call (kernel.c mt_init, 0x4000053E: before stock's BSS clear and main,
 * interrupts masked, the data cache off) with its own polled drivers (csrc/multitone/early/): keys (the panel asked as
 * the bootstrap asks it), the panel out, the +Drive READ ONLY. A decision it cannot take there is DEFERRED: it puts
 * everything back and returns, and the late hook (mt1_late, 0x400cf0f2) decides exactly as before, through stock's
 * driver: keys not reported, STOP held (recovery stays stock's path, unchanged), the +Drive not up, a read failing, a
 * scheduled erase, anything the format guard would ask about, a staged guest the kernel refuses. Nothing is ever
 * written to the +Drive early (option D): the root's new value travels in the mark (spare[1], packed) and is written
 * by the guest through stock's driver (fgstate.c mt1_dfr), or by stage 1's own late hook when stock goes on. */
enum {
    MT1_EV_NOT_RUN = 0, MT1_EV_DEFER = 1,     /* the late hook decides, as before */
    MT1_EV_STOCK = 2,                         /* decided: stock goes on (why: MT1_WHY_*), the late hook only finishes */
    MT1_EV_RESET = 3, MT1_EV_JUMP = 4         /* chained: our soft reset; the jump without it */
};
enum {
    MT1_ED_KEYS = 1, MT1_ED_STOP = 2, MT1_ED_MMC = 3, MT1_ED_DRIVE = 4, MT1_ED_READ = 5, MT1_ED_ERASE = 6,
    MT1_ED_GUARD = 7, MT1_ED_CHECK = 8
};
#define MT1_EARLY_KEYS_MS 100u               /* the panel's seven reports (the bootstrap waits up to ~100 ms a byte) */
#define MT1_EARLY_ASK_MS  20u                /* menu.c early: the panel asked for its full key state this often (s1early.c) */

struct mt1_early {                           /* in the kernel's .data (the emulator's checks read it) */
    volatile uint32_t verdict, why;          /* MT1_EV_*; MT1_ED_* (deferred) or MT1_WHY_* (decided, chained) */
    volatile uint32_t keys1, keys2;          /* channels 1 and 2 as the panel reported them (0 when not reported) */
    volatile uint32_t mmc, park, diff, drained;  /* e_mmc_init's result, e_mmc_park's, e_check's mask, e_panel_drain's */
    volatile uint32_t root_word;             /* the root to write (MT1_RW_*), 0: none */
    volatile uint32_t io_err, drew, fg_end;  /* reads failed; frames sent; the format guard's prediction (mt1_fg.end) */
    volatile uint32_t t_entry, t_keys, t_mmc, t_exit;   /* DMA timer 0 */
};
extern struct mt1_early mt1_early_st;
extern uint32_t mt1_io_early;                /* 1 while the early decision runs: the io below takes the early drivers */
void mt1_early(void);                        /* kernel.c mt_init, no mark (or one with no MBHO magic) */
uint32_t mt1_decide(uint32_t keys2);         /* stage1.c: PLAY, the root, a pick (no STOP): -> a why when stock goes on */

/* the io both halves use (s1early.c): stock's driver, panel sender and key state late; the early drivers early */
int mt1_rd(uint32_t sector, uint32_t bytes, void *buf);
uint32_t mt1_keys12(void);                   /* channel 1 | channel 2 << 8 */
void mt1_keys_open(void);                    /* the menu opens: early, the panel's change reports from now */

void mt1_p_group(uint32_t col, uint32_t page, const uint8_t *b8);
void mt1_p_show(void);
volatile uint8_t *mt1_p_back(void);          /* stock's BACK late (0 when not valid); early: our copy of the glass */
uint32_t mt1_fg_predict(void);               /* fmtguard.c: the guard's prediction alone (mt1_fg.end says why) */

/* the root's new value in one word (the mark's spare[1], mt1_early.root_word): tag 0xA5, spare flags (4 bits),
 * last_why (5), pending (1), tries (8, saturated), pick (6) */
#define MT1_RW_TAG       0xA5000000u
/* the early decision's stamps, 4 words in the mark's spare bytes (after the 112-byte mark, before mt1_keep's): they
 * outlive our soft reset and the kernel's wipe of the mark. 0: 0xE1 | verdict | why | keys2; 1: keys1 | mmc | park |
 * diff (low 8); 2: DMA timer 0 ticks from mt_init to the exit; 3: the root word */
#define MT1_EARLY_STAMP_AT (MT_MARK + 0x70u)
uint32_t mt1_root_pack(const struct mt1_root *r);
int mt1_root_unpack(uint32_t w, struct mt1_root *r);   /* -> 0 and R (CRC filled), or -1 when W is no root word */

struct mt1_dfr {                             /* fgstate.c: the deferred root write, in a guest the kernel booted */
    volatile uint32_t word, done, rc, calls; /* rc: 1 written, 2 not now (state, drive), 3 not stock's driver, 4 failed */
};
extern struct mt1_dfr mt1_dfr;
enum { MT1_DFR_WRITTEN = 1, MT1_DFR_NOT_NOW = 2, MT1_DFR_DRIVER = 3, MT1_DFR_FAILED = 4 };

#endif
