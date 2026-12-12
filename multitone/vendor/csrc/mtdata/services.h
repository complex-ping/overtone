/* Multitone's services (MTSV, 2026-12-10; the User: "Can we call multitone function from flash? That would be better"):
 * code stage 1 keeps resident in the kernel's reserved RAM for the guests it boots, so a guest carries a few
 * forwarders (svstub.c) instead of the code. docs/design/multitone/services.md.
 *
 * WHERE: a CODE chunk of stage 1's image, loaded by the platform loader at every boot (before the kernel's chunk) at
 * MT_SV_AT, the top 64 KiB of the window's container part (mt.h MT_WIN_END is MT_SV_AT: nothing is staged there). No
 * guest writes the window (the registry's reserved range; measured 2026-12-10: Wishes boot + engine, RIFT boot).
 *
 * THE TABLE: the chunk's first bytes. magic "MTSV", version (major << 16 | minor), count, len (the chunk's bytes,
 * table included), crc (CRC-32, mt_crc32, of the chunk's bytes from MT_SV_BODY to len), release (stage 1's
 * MT1_RELEASE, major << 16 | minor << 8 | patch: what a guest names in its error), then COUNT
 * entries {fn, caps}. An entry's index never changes; a new one is appended (minor + 1). caps bit 0: the entry is
 * there, as this header describes it. A new major is a new ABI: a guest built for another major takes no service.
 *
 * THE RULES of the code in the chunk: no data, no BSS (the caller passes every state and buffer), no stock call, no
 * stock address (the +Drive through the caller's struct mt_io, the sampler through struct mt_ids_host), nothing
 * outside the chunk but what the caller hands it. It runs in the caller's task, on the caller's stack.
 *
 * A GUEST'S CHECK (svstub.c, once a boot): magic, major, count, len inside 64 KiB, the CRC, each entry it calls
 * inside the chunk. Any check failing (no stage 1: flashed alone; a stage 1 without services: the window's bytes
 * there are a staged container's or nothing; a broken chunk) -> no service: no identity (0, which no identity is:
 * bit 0 is always set), no sidecar written, SIDECAR "not supported", USED IN "no identity yet". Never a call. */
#ifndef MTDATA_SERVICES_H
#define MTDATA_SERVICES_H

#include "lookup3_dt2.h"
#include "sidecar.h"

#define MT_SV_AT      0x47EF0000u
#define MT_SV_MAX     0x10000u                  /* to the kernel's chunk (mt.h MT_LOAD) */
#define MT_SV_MAGIC   0x4D545356u               /* 'MTSV' */
#define MT_SV_MAJOR   1u
#define MT_SV_MINOR   1u                        /* 1 (stage 1 1.1.0, 2026-12-12): MT_SV_LIMITS */
#define MT_SV_BODY    24u                       /* the CRC covers the chunk from here: the entries, the code */

/* the entries (an index never changes) */
#define MT_SV_L3            0u      /* mt_l3 */
#define MT_SV_SID_BEGIN     1u
#define MT_SV_SID_FEED      2u
#define MT_SV_SID_FEED_LE   3u      /* mt_sid_feed_le */
#define MT_SV_SID_END       4u
#define MT_SV_SP_HEAD_PUT   5u
#define MT_SV_SP_ENTRY_PUT  6u
#define MT_SV_SP_STORE      7u
#define MT_SV_SP_STATE      8u
#define MT_SV_SP_BYTES      9u
#define MT_SV_SP_LISTS      10u
#define MT_SV_SP_CMD        11u
#define MT_SV_IDS_POLL      12u     /* mt_ids_poll */
#define MT_SV_IDS_LIB_PUT   13u     /* mt_ids_lib_put */
#define MT_SV_IDS_UIN_START 14u     /* mt_ids_uin_start */
#define MT_SV_IDS_UIN_SLOT  15u     /* mt_ids_uin_slot */
#define MT_SV_LIMITS        16u     /* (minor 1) not code: struct mt_sv_limits, stage 1's guest-size limits */
#define MT_SV_COUNT         17u

struct mt_sv_ent {
    const void *fn;
    mt_u32 caps;
};

struct mt_sv_head {
    mt_u32 magic, version, count, len, crc, release;
    struct mt_sv_ent e[MT_SV_COUNT];
};

/* ENTRY MT_SV_LIMITS (minor 1; 2026-12-12, the User: a later change of the guest size limits needs only a new stage 1
 * and the web page, never a guest recompile): its fn points to this record, right after the table (inside the chunk,
 * before its code: the ColdFire check scans from the record's end), its caps bit 0 set. The limits a guest's receiver
 * (guestrx.c, through s1.h mt1_lim_get) checks a BEGIN2 against, as the stage 1 that booted it checks the slot.
 *   magic 'MTLM'; version major << 16 | minor (a reader takes any minor of its major and reads only the fields it
 *   knows); size, the record's bytes (MT_SV_LIM_WORDS words for major 1); then the fields; spare words are 0 until a
 *   later minor gives them a meaning (e.g. the slot span a guest may use); check, the last word: ~ the XOR of every
 *   word before it.
 * Version 1.0's fields: img_max (s1.h MT1_IMG_MAX: the unpacked MAIN OS, format v2), v2_room (MT1_V2_ROOM: the v2
 * ranges' staged bytes, each padded to 4), v1_room (MT1_CONT_MAX - 512: a v1 container's bytes). A reader takes the
 * record only when the table holds (magic, major, count, len) and the record holds (inside the chunk, magic, major,
 * size, check) and its values are under 16 MiB (s1.h MT1_LIM_CAP, a bound against nonsense: stage 1 places a slot with
 * its own limits); else it keeps its compiled values. */
#define MT_SV_LIM_MAGIC   0x4D544C4Du           /* 'MTLM' */
#define MT_SV_LIM_MAJOR   1u
#define MT_SV_LIM_MINOR   0u
#define MT_SV_LIM_WORDS   16u
struct mt_sv_limits {
    mt_u32 magic, version, size;
    mt_u32 img_max, v2_room, v1_room;
    mt_u32 spare[MT_SV_LIM_WORDS - 7u];
    mt_u32 check;
};

/* -- a guest's side (svstub.c, svneed.c) -------------------------------------------------------------------------- */
#define MT_SV_OK      0
#define MT_SV_NONE    1                         /* no table here (no stage 1, or a stage 1 without services) */
#define MT_SV_BROKEN  2                         /* a table of this major whose bounds or CRC fail */
int mt_sv_check(void);                          /* once a boot: MT_SV_OK, MT_SV_NONE or MT_SV_BROKEN */
const struct mt_sv_head *mt_sv(mt_u32 f);       /* the table when entry F is offered, else 0 (silent) */

/* one service a User's action needs (svneed.c, Wishes): ENTRY, the table's minor it came with, a bit of its own for
 * "told once this boot", and what the User is told (up to 20 characters each): NO_MT when no Multitone kernel booted
 * this firmware (flashed as the OS, or STOP), OLD when a Multitone lacks it (no table, an older minor, the entry not
 * offered: "<WHAT> NEEDS MT <first stage 1 with it>"); a table whose bounds or CRC fail: "MULTITONE DAMAGED" */
struct mt_sv_use {
    mt_u8 entry, minor, once;
    const char *no_mt, *old;
};
/* -> 1 offered; else 0, and the first time this boot for U, its reason in our message box */
int mt_sv_need(const struct mt_sv_use *u);

/* frames as a sampler keeps them (little-endian int16), fed big-endian to an identity begun by mt_sid_begin; *CARRY
 * holds an odd byte (0x100 | the byte) across calls (0 to start) */
void mt_sid_feed_le(struct mt_l3 *s, const mt_u8 *p, mt_u32 n, mt_u32 *carry);

/* -- the identity engine (ids.c): a DN2 sampler's library and pool identities, its sidecars, USED IN ---------------
 *
 * THE LIBRARY'S IDENTITIES (format DN2H, registry line 23): one per library entry, MT_IDS_LIB entries, two arrays of
 * u32 on the +Drive (big-endian): the hashes at MT_IDS_SECTOR .. + 127, the ties at + 128 .. + 255. Entry K holds when
 * its hash has bit 0 set and its tie is the entry's tie now (its frames' sum, first sector and frame count). The hash's
 * sector is written first, the tie's last. A whole copy in RAM.
 * THE POOL'S IDENTITIES (RAM only, up to MT_IDS_POOL slots): from the slot's library entry (its LIBID), else hashed
 * from the pool's frames; keyed by the slot's address, frames, format and LIBID.
 * THE HASHER: one sample at a time, MT_IDS_PASS bytes a poll: the pool's slots first, then the library's entries.
 * THE SIDECAR (MTSP): a slot noted (st->note_slot, the guest's saver task) is written once the pool is that
 * project's (host->pool_is); PENDING while an identity is missing, written again once a whole sweep finds them all
 * and the slot's tie still holds. A note not settled within 30,000 host->now() ticks is dropped.
 * USED IN: a library entry's identity looked for in every project slot's sidecar, two places a poll. */
#define MT_IDS_SECTOR 0x5EF100u
#define MT_IDS_LIB    16384u
#define MT_IDS_POOL   512u
#define MT_IDS_PASS   4096u

struct mt_ids_host {
    const struct mt_io *io;     /* sectors: read (any), write (the guest lets DN2H's and the MTSP places through) */
    int (*read_n)(mt_u32 sector, mt_u32 bytes, void *buf);    /* DN2H's 64 KiB arrays, each at once */
    /* the guest's words the engine reads (the DN2 sampler's lineage: Wishes, RIFT) */
    const volatile mt_u32 *drive_up, *drive_sectors;        /* the +Drive's driver: up, its size in sectors */
    const volatile int *erasing;                            /* an erase running: no write */
    const volatile int *lib_state;                          /* 2: the library's list read */
    const volatile int *pl_on, *pl_owner;                   /* the pools: on, whose */
    const volatile signed char *active;                     /* the active project's slot */
    const volatile mt_u32 *ticks;                           /* the audio frames (1,500 a second) */
    const volatile int *fb_open, *fb_menu;                  /* the browser open, its menu (1: SAMPLE ACTION) */
    volatile int *redraw;                                   /* set: the overlay to redraw */
    int (*pl_busy)(void);       /* a pool switch running */
    int (*lib_busy)(void);      /* a send or a change on the library: later */
    int (*lib_used)(int k);
    int (*lib_fmt)(int k);      /* 1: int16 */
    mt_u32 (*lib_sum)(int k);
    mt_u32 (*lib_frames)(int k);
    mt_u32 (*lib_first)(int k);
    int (*lib_read)(int k, mt_u32 off, mt_u32 bytes, void *buf);
    int (*slot)(int k, mt_u32 *addr, mt_u32 *frames, mt_u32 *fmt, mt_u32 *libid);   /* -> 0, or an empty slot */
    int (*quiet)(void);         /* the pool's image may be read now */
    const mt_u8 *(*frames)(mt_u32 addr, mt_u32 off, mt_u32 bytes, mt_u8 *buf);
    const char *(*name)(int k);
    int (*refs)(mt_u32 *used);  /* the pool slots referenced, a bit each -> 0, or not known */
};

/* the engine's state, at the start of the caller's RAM block (MT_IDS_BYTES); the guest zeroes it once a boot and
 * sets writer, version and pool_n; the rest is the engine's */
struct mt_ids {
    mt_u32 writer, version, pool_n;                     /* the guest's: MTSP's writer number, version; pool slots */
    volatile int note_slot;                             /* the guest's saver task: a slot written (-1 none) */
    int id_state;                                       /* 0 not read, 1 in RAM, -1 the read failed */
    mt_u32 id_writes, hashed, fails, sp_writes, sp_pending_writes, sp_dropped;
    int sp_last, sp_slot, sp_redo;
    mt_u32 sp_since;
    int h_kind, h_k, x_slot, p_complete;
    mt_u32 h_at, h_bytes, h_key, h_carry, h_addr, pcur, lcur, xk, p_unknown;
    struct mt_l3 h_s;
    int uin_state, uin_at, uin_found, uin_unknown;     /* USED IN: 0 none, 1 searching, 2 done, 3 no identity yet */
    mt_u32 uin_used[4], uin_hash, uin_size;
    mt_u32 refs[MT_IDS_POOL / 32];
};

/* the block: the state, then the buffers, then the arrays */
#define MT_IDS_BUF    0x00400u                          /* 4.5 KB: whole sectors of frames, a slot's first sector */
#define MT_IDS_UNAME  0x01600u                          /* USED IN: the listed projects' names, 128 x 17 */
#define MT_IDS_PH     0x02000u                          /* the pool's hashes */
#define MT_IDS_PK     0x02800u                          /* ... the key each was found for */
#define MT_IDS_IDH    0x10000u                          /* the library's hashes */
#define MT_IDS_IDT    0x20000u                          /* ... their ties */
#define MT_IDS_SC     0x30000u                          /* a whole sidecar (MT_SP_LMAX) */
#define MT_IDS_BYTES  (MT_IDS_SC + MT_SP_LMAX)
_Static_assert(sizeof(struct mt_ids) <= MT_IDS_BUF && MT_IDS_BUF + MT_IDS_PASS + 512u <= MT_IDS_UNAME
               && MT_IDS_UNAME + 128u * 17u <= MT_IDS_PH && MT_IDS_PK + 4u * MT_IDS_POOL <= MT_IDS_IDH,
               "the identity engine's block");

void mt_ids_poll(const struct mt_ids_host *h, struct mt_ids *st);                       /* every UI pass */
void mt_ids_lib_put(const struct mt_ids_host *h, struct mt_ids *st, int k, mt_u32 hash);   /* an import's identity */
void mt_ids_uin_start(const struct mt_ids_host *h, struct mt_ids *st, int k);           /* USED IN for entry K */
int mt_ids_uin_slot(const struct mt_ids *st, int i);    /* USED IN's I-th project listed (0..found-1) -> its slot, -1 */

#endif
