/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Overtone as a Multitone member (w0ts, 2026-12-11): the glue between Overtone 1.15's build and Multitone's shared C.
 *
 * Overtone's own code is not changed. This chunk is added to its MAIN OS, and a few stock 1.12 sites that Overtone
 * leaves as stock are detoured here (multitone/build_mt.py lists them). Stage 1's stock 1.12 member
 * (dn2-wishes csrc/multitone/s1member.c, the reference implementation) is the model; the shared C (csrc/mtdata:
 * record.c, stamp.c, boot.c, boot112.c, slotchk.c, slotchk112.c and their two .S) is built unchanged beside it.
 *
 * What it does:
 *   - its identity is its MTFW descriptor (registry line 5, OVTN: w0ts . Overtone . 1.15; opens Elektron . DN2 .
 *     1.0 .. 1.12 and w0ts . Overtone . 1.15 .. 1.15; runs types 0..4 and 31..34), passed as MT_FW_DESC by build_mt.py;
 *   - the project settings' record: a 14-byte link in the settings' stored tail (stored + 544, bytes stock's saver
 *     zeroes and its loader never reads), the record in a cell DN2W (0x5D8000.., the kernel's format): the project
 *     stamp at every settings SAVE (PID and MADE at the first stamped save, LAST = this build, USES = the types the
 *     live kits' sounds use, as stored, and the record's sections); every other section is kept byte for byte;
 *   - the working project's check at power-on (boot112.c, spec/data-rule.md 5.2) and a slot's check before it loads
 *     (slotchk112.c, 5.3), with stock's own YES / NO window;
 *   - the machine types on the +Drive (the registry's rule: a line's engines in its own block): Overtone runs THRU,
 *     SOPHIE, LOOP and MACHINEDRUM as types 5..8 in RAM and on the DSP, as Overtone 1.15 does; a sound is STORED as
 *     31..34 (the saver's copy of the type, ovt_type_out) and a stored 31..34 loads as 5..8 (ovt_type_in). A stored
 *     5..8 is Overtone's only in a project that carries no member's stamp (LAST stock's: number 0), the projects
 *     Overtone saved before it was a member; in any other project it loads as stock loads a type it does not run:
 *     FM TONE (0), so a dn2mk2 or Wishes sound is never read as an Overtone machine;
 *   - the healthy report after 30 s of UI when stage 1 booted it (mtguest.c), and the 7D 03 receiver (guestrx.c).
 * Stock's tasks run the LOAD / SAVE hooks: RAM only, interrupts masked for the hand-over. The +Drive is read and
 * written by the UI loop (ovm_poll) and at the power-on check, through stock's block driver. */

#include "mtdata.h"
#include "boot.h"
#include "slotchk.h"

typedef mt_u32 u32;
typedef mt_u8 u8;
#define D_ __attribute__((section(".data")))

#ifndef MT_FW_DESC
#error "MT_FW_DESC: the MTFW descriptor's bytes, passed by multitone/build_mt.py"
#endif

#define DRV_READ    ((int (*)(u32, u32, void *))0x4012C87Au)
#define DRV_WRITE   ((int (*)(u32, u32, const void *))0x4012CA60u)
#define DRV_READY   (*(volatile u32 *)0x4461C68Cu)
#define DRV_SECTORS (*(volatile u32 *)0x4461C6B0u)
#define FRAMES      (*(volatile u32 *)0x4058F8D4u)  /* stock's frame clock, 1,500 a second */
#define OVT_POLL    ((int (*)(void *))0x46808942u)  /* Overtone 1.15's own UI-loop call at 0x4002e464 (it calls isDirty) */

#define PS_LANE     544u                         /* the settings' link (dn2-wishes csrc/wishes/item.c) */
#define KIT0        0x4210D08Cu                  /* the live kits */
#define KIT_BYTES   23921u
#define KITS        129u
#define KIT_SOUND0  52u
#define SOUND_BYTES 1163u
#define SOUND_TYPE  0xDEu                        /* the live sound's machine type */

#define CELL0       0x5D8000u                    /* the cells (DN2W, the kernel's format) */
#define CELLS       92160u
#define CELL_END    (CELL0 + CELLS)
#define CELL_MAGIC  0x444E3257u                  /* 'DN2W' */
#define CELL_VER    1u
#define KIND_PROJECT 5u
#define CHECK_XOR   0x57495348u
#define HEAD        20u
#define AT_CHECK    508u
#define PROBE       64u

/* Overtone's machines: the live / DSP types and the stored ones (the registry's OVTN block) */
#define OVT_LIVE_LO   5u
#define OVT_LIVE_HI   8u
#define OVT_STORE_LO  31u
#define OVT_STORE_HI  34u
#define OVT_SHIFT     (OVT_STORE_LO - OVT_LIVE_LO)

enum { R_NONE = 0, R_WANT = 1, R_HAVE = 2, R_BAD = 3 };

struct ovm_mem {                                 /* the emulator's checks read it (build_mt.py's symbols) */
    volatile u32 member;                         /* 1: the descriptor checks and the member's work runs */
    volatile u32 loads, saves, stamps, kept, skips;
    volatile u32 rec_state, rec_len, rec_ver, gen, pend_seq, done_seq;
    volatile u32 cells_read, cells_written, cells_found, io_fails, lost;
    volatile u32 desc_ok;
    volatile u32 legacy;                         /* 1: the project in RAM carries no member's stamp (5..8 are ours) */
    volatile u32 legacy_why;                     /* how legacy was last set: 1 power-on, 2 a slot load, 3 NEW */
    volatile u32 types_in, types_out, types_dropped;
};

const u8 ovm_desc[] = MT_FW_DESC;
struct ovm_mem ovm_mem D_ __attribute__((aligned(4))) = {0};
static u8 rec[MT_REC_MAX] D_ __attribute__((aligned(4))) = {0};
static u8 link_in[MT_LINK_BYTES] D_ = {0};
static struct mt_link want D_ __attribute__((aligned(4))) = {0};
static u8 pend[MT_REC_MAX] D_ __attribute__((aligned(4))) = {0};
static u32 pend_len D_ = 0, pend_ver D_ = 0;
/* the sectors stock's +Drive driver reads and writes by DMA: in BSS, outside the chunk's image (the platform loader
 * zeroes it), so no DMA ever writes into the bytes the build places (dn2-wishes' RAM guard) */
static u8 csec[512] __attribute__((aligned(16)));
static u8 cwork[512] __attribute__((aligned(16)));
static u8 lsec[512] __attribute__((aligned(16)));              /* the legacy test's sectors (stock's tasks) */
static u8 lstamp[512] __attribute__((aligned(16)));
u8 ovm_dma[512] __attribute__((aligned(16)));                  /* boot112.c's sector (MT112_DMA) */
static u32 pid_count D_ = 0;
u32 mt1_switches D_ = 0;                                     /* stock's project LOADs and NEWs (ovmt.S) */

static u32 get32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static void copy(u8 *d, const u8 *s, u32 n)
{
    while (n--)
        *d++ = *s++;
}

static u32 mask(void)
{
    u32 sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) :: "memory");
    return sr;
}

static void unmask(u32 sr)
{
    __asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "memory");
}

static int drive_ok(void)
{
    return DRV_READY && DRV_SECTORS >= CELL_END;
}

static u32 check(const u8 *p)
{
    u32 a = 1, b = 0, k;
    for (k = 0; k < AT_CHECK; k++) {
        a += p[k];
        b += a;
    }
    return (b << 16 ^ a) ^ CHECK_XOR;
}

static int cell_valid(const u8 *p)
{
    return get32(p) == CELL_MAGIC && p[4] == CELL_VER && (u32)(p[6] << 8 | p[7]) <= MT_REC_MAX
           && get32(p + AT_CHECK) == check(p);
}

static u32 cell_of(u32 h0, u32 i)
{
    return CELL0 + (h0 % CELLS + i) % CELLS;
}

/* -- the identity ---------------------------------------------------------------------------------------------- */

static int self(struct mt_self *s)
{
    return mt_desc_self(ovm_desc, sizeof ovm_desc, s);
}

int mt112_self(struct mt_self *s)
{
    if (!ovm_mem.member)
        return -1;
    return self(s);
}

int mt_me(struct mt_self *s)                     /* slotchk112.c's name for it */
{
    return mt112_self(s);
}

u32 mt112_switched(void)
{
    return mt1_switches;
}

/* -- the machine types: live 5..8 <-> stored 31..34 ----------------------------------------------------------- */

/* the stored type a live one is saved as */
static u32 type_stored(u32 live)
{
    return live - OVT_LIVE_LO <= OVT_LIVE_HI - OVT_LIVE_LO ? live + OVT_SHIFT : live;
}

/* the sound loader, just past its value loop (ovmt.S ovt_type_in_stub): STORED -> the live type stock's own bound
 * then tests (Overtone's: 0..8 kept, any other 0) */
u32 ovt_type_in(u32 stored)
{
    stored &= 0xFFu;
    if (stored - OVT_STORE_LO <= OVT_STORE_HI - OVT_STORE_LO) {
        ovm_mem.types_in++;
        return stored - OVT_SHIFT;
    }
    if (stored - OVT_LIVE_LO <= OVT_LIVE_HI - OVT_LIVE_LO && !ovm_mem.legacy) {
        ovm_mem.types_dropped++;
        return 0;                                /* another line's 5..8: FM TONE, as stock loads a type it lacks */
    }
    return stored;
}

/* the sound saver's copy of the type (ovmt.S ovt_type_out_stub): LIVE -> the byte stored */
u32 ovt_type_out(u32 live)
{
    u32 s = type_stored(live & 0xFFu);
    if (s != (live & 0xFFu))
        ovm_mem.types_out++;
    return s;
}

/* -- which projects' 5..8 are Overtone's ---------------------------------------------------------------------- */

static int rd(u32 sector, u8 *buf)
{
    return DRV_READ(sector, 512u, buf);
}

static int wr(u32 sector, const u8 *buf)
{
    return DRV_WRITE(sector, 512u, buf);
}

static const struct mt_io io = {rd, wr};

/* LAST (an identity body): stock's number 0 (no stamp at all counts as Elektron . DN2 . 1.12) */
static u32 last_is_stock(const u8 *last)
{
    return last[0] == 0u && last[1] == 0u;
}

/* at power-on, before boot112.c's check: the working project's stamp */
static void legacy_boot(void)
{
    struct mt_self me;
    u8 last[MT_ID_BODY];
    u32 bank = 0;
    ovm_mem.legacy = 0;
    ovm_mem.legacy_why = 1;
    if (!drive_ok() || self(&me))
        return;                                  /* unknown: never read another line's 5..8 as ours */
    (void)mt_boot_check(&me, &io, lsec, last, &bank);
    ovm_mem.legacy = last_is_stock(last);
}

/* ProjectManager's interactive load of SLOT (ovmt.S ovm_slot_load_hook, before slotchk112.c's own check) */
void ovm_slot_load(u32 slot)
{
    struct mt_self me;
    u8 last[MT_ID_BODY];
    u32 s = mt_slot_sector(slot);
    ovm_mem.legacy_why = 2;
    if (!s || !drive_ok() || self(&me) || rd(s, lsec) || rd(MT_STAMP_SLOT(slot), lstamp)) {
        ovm_mem.legacy = 0;
        return;
    }
    (void)mt_slot_verdict(&me, lsec, lstamp, last);
    ovm_mem.legacy = last_is_stock(last);
}

/* NEW (ovmt.S): a new project holds stock's sounds only; its 5..8 can only come from a sound loaded into it */
void ovm_new(void)
{
    ovm_mem.legacy = 0;
    ovm_mem.legacy_why = 3;
}

/* -- power-on -------------------------------------------------------------------------------------------------- */

/* at 0x400cf0f2 (ovmt.S ovm_late), before stock reads the working project */
void ovm_boot(void)
{
    struct mt_self me;
    ovm_mem.desc_ok = self(&me) == 0;
    ovm_mem.member = ovm_mem.desc_ok;
    if (!ovm_mem.member)
        return;
    legacy_boot();
    mt112_boot();
}

/* -- what the live project uses -------------------------------------------------------------------------------- */

static void project_uses(struct mt_uses *u, const u8 *r, u32 len, u32 ver)
{
    mt_uses_clear(u);
    for (u32 n = 0; n < KITS; n++)
        for (u32 t = 0; t < 16u; t++) {
            u32 ty = *(volatile const u8 *)(KIT0 + KIT_BYTES * n + KIT_SOUND0 + SOUND_BYTES * t + SOUND_TYPE);
            if (ty < 0x80u)
                mt_uses_type(u, type_stored(ty));    /* (as the +Drive holds it; a negative type is none) */
        }
    mt_uses_record(u, r, len, ver);
}

void mt112_uses(struct mt_uses *u)
{
    static u8 copy_rec[MT_REC_MAX] D_ __attribute__((aligned(4)));
    u32 sr = mask(), len = 0, ver = 1;
    if (ovm_mem.rec_state == R_HAVE) {
        len = ovm_mem.rec_len;
        ver = ovm_mem.rec_ver;
        copy(copy_rec, rec, len);
    }
    unmask(sr);
    project_uses(u, copy_rec, len, ver);
}

/* -- the settings' LOAD and SAVE (stock's tasks: RAM only) ----------------------------------------------------- */

void mt1_ps_load(u32 live, const u8 *stored)
{
    struct mt_link k;
    (void)live;
    if (!ovm_mem.member)
        return;
    ovm_mem.loads++;
    u32 sr = mask();
    ovm_mem.gen++;
    copy(link_in, stored + PS_LANE, MT_LINK_BYTES);
    if (mt_link_decode(link_in, &k)) {
        want.h0 = k.h0;
        want.h1 = k.h1;
        want.len = k.len;
        want.version = k.version;
        ovm_mem.rec_state = R_WANT;
    } else {
        ovm_mem.rec_state = R_NONE;
        ovm_mem.rec_len = 0;
        ovm_mem.rec_ver = 1;
    }
    unmask(sr);
}

static void new_pid(u8 *pid, u32 live)
{
    u8 s[64];
    for (u32 k = 0; k < sizeof s; k++)
        s[k] = *(volatile const u8 *)(live + k);
    u32 a = mt_xxh32(s, sizeof s, FRAMES ^ ++pid_count);
    u32 b = mt_xxh32(s, sizeof s, a ^ 0x9E3779B9u ^ FRAMES);
    put32(pid, a);
    put32(pid + 4, b);
}

void mt1_ps_save(u8 *stored, u32 live)
{
    static u8 work[MT_REC_MAX] D_ __attribute__((aligned(4)));
    struct mt_self me;
    struct mt_uses u;
    struct mt_link k;
    u8 pid[8], link[MT_LINK_BYTES];
    u32 len, ver, sr;
    int r;

    if (!ovm_mem.member)
        return;
    ovm_mem.saves++;
    sr = mask();
    u32 state = ovm_mem.rec_state;
    len = ovm_mem.rec_len;
    ver = ovm_mem.rec_ver;
    if (state == R_HAVE)
        copy(work, rec, len);
    copy(link, link_in, MT_LINK_BYTES);
    unmask(sr);
    if (state == R_WANT || state == R_BAD) {
        copy(stored + PS_LANE, link, MT_LINK_BYTES);   /* not read: kept as loaded (another firmware's record) */
        ovm_mem.kept++;
        return;
    }
    if (state == R_NONE) {
        len = 0;
        ver = 1;
    }
    if (self(&me)) {
        ovm_mem.skips++;
        return;
    }
    project_uses(&u, work, len, ver);
    new_pid(pid, live);
    r = mt_stamp(work, len, &ver, MT_REC_MAX, me.id, &u, pid);
    if (r <= 0) {
        if (state == R_HAVE)
            copy(stored + PS_LANE, link, MT_LINK_BYTES);
        ovm_mem.skips++;
        return;
    }
    mt_hash(work, (u32)r, &k.h0, &k.h1);
    k.len = (u32)r;
    k.version = ver;
    mt_link_encode(link, &k);
    copy(stored + PS_LANE, link, MT_LINK_BYTES);
    ovm_mem.stamps++;
    sr = mask();
    int changed = state != R_HAVE || (u32)r != len || ovm_mem.rec_ver != ver;
    for (u32 i = 0; !changed && i < (u32)r; i++)
        changed = rec[i] != work[i];
    copy(rec, work, (u32)r);
    ovm_mem.rec_len = (u32)r;
    ovm_mem.rec_ver = ver;
    ovm_mem.rec_state = R_HAVE;
    copy(link_in, link, MT_LINK_BYTES);
    if (changed) {
        copy(pend, work, (u32)r);
        pend_len = (u32)r;
        pend_ver = ver;
        ovm_mem.pend_seq++;
    }
    unmask(sr);
}

/* -- the UI loop: the cells ------------------------------------------------------------------------------------ */

static void read_want(void)
{
    struct mt_link k;
    u32 sr = mask();
    k.h0 = want.h0;
    k.h1 = want.h1;
    k.len = want.len;
    k.version = want.version;
    u32 gen = ovm_mem.gen;
    unmask(sr);
    u32 found = 0;
    for (u32 i = 0; i < PROBE; i++) {
        if (DRV_READ(cell_of(k.h0, i), 512u, csec)) {
            ovm_mem.io_fails++;
            return;
        }
        ovm_mem.cells_read++;
        if (!cell_valid(csec))
            break;
        u32 n = (u32)(csec[6] << 8 | csec[7]), h0, h1;
        if (get32(csec + 8) != k.h0 || get32(csec + 12) != k.h1 || n != k.len)
            continue;
        mt_hash(csec + HEAD, n, &h0, &h1);
        if (h0 == k.h0 && h1 == k.h1 && mt_rec_valid(csec + HEAD, n, k.version)) {
            found = 1;
            break;
        }
    }
    sr = mask();
    if (gen == ovm_mem.gen && ovm_mem.rec_state == R_WANT) {
        if (found) {
            copy(rec, csec + HEAD, k.len);
            ovm_mem.rec_len = k.len;
            ovm_mem.rec_ver = k.version;
            ovm_mem.rec_state = R_HAVE;
        } else {
            ovm_mem.rec_state = R_BAD;
        }
    }
    unmask(sr);
}

static int write_pend(void)
{
    u32 sr = mask();
    u32 seq = ovm_mem.pend_seq, len = pend_len, ver = pend_ver, h0, h1;
    for (u32 k = 0; k < 512u; k++)
        cwork[k] = 0;
    copy(cwork + HEAD, pend, len);
    unmask(sr);
    mt_hash(cwork + HEAD, len, &h0, &h1);
    put32(cwork, CELL_MAGIC);
    cwork[4] = CELL_VER;
    cwork[5] = KIND_PROJECT;
    cwork[6] = (u8)(len >> 8);
    cwork[7] = (u8)len;
    put32(cwork + 8, h0);
    put32(cwork + 12, h1);
    cwork[19] = ver == 2u ? 2u : 0u;
    put32(cwork + AT_CHECK, check(cwork));
    for (u32 i = 0; i < PROBE; i++) {
        u32 s = cell_of(h0, i);
        if (DRV_READ(s, 512u, csec)) {
            ovm_mem.io_fails++;
            return 0;
        }
        ovm_mem.cells_read++;
        if (cell_valid(csec)) {
            if (get32(csec + 8) == h0 && get32(csec + 12) == h1) {
                ovm_mem.cells_found++;
                ovm_mem.done_seq = seq;
                return 1;
            }
            continue;
        }
        if (DRV_WRITE(s, 512u, cwork)) {
            ovm_mem.io_fails++;
            return 0;
        }
        ovm_mem.cells_written++;
        ovm_mem.done_seq = seq;
        return 1;
    }
    ovm_mem.lost++;
    ovm_mem.done_seq = seq;
    return 1;
}

static void member_poll(void)
{
    if (!drive_ok())
        return;
    if (ovm_mem.rec_state == R_WANT)
        read_want();
    else if (ovm_mem.pend_seq != ovm_mem.done_seq)
        write_pend();
}

int mt1_quest_poll(void *screen, int r);         /* (s1quest.c: the LOAD / NEW question on a quiet main page) */
void mt_slotchk_poll(void);                      /* (slotchk112.c) */
void mt_rx_poll(void);                           /* (guestrx.c: RESTART) */
void mt_guest_poll(void);                        /* (mtguest.c: the healthy report) */
void ovs_poll(void);                             /* (ovset.c: REMOTE CONTROL's sector) */
int ovm_dbg_poll(void);                          /* (ovdbg.c: the test channel) */

/* the UI loop's redraw test (0x4002e464): Overtone 1.15's own call there first (it calls stock's isDirty and runs its
 * UI work), then the receiver's and the member's */
int ovm_poll(void *screen)
{
    int r = OVT_POLL(screen);
    mt_rx_poll();
    mt_guest_poll();
    ovs_poll();                                  /* REMOTE CONTROL: OVSS read once, written after a change (ovset.c) */
    ovm_dbg_poll();                              /* the test channel: queued keys, auto-disarm (ovdbg.c; 0: no glass) */
    if (!ovm_mem.member)
        return r;
    r = mt1_quest_poll(screen, r);
    if (mt112_armed)
        return r;
    mt_slotchk_poll();
    member_poll();
    return r;
}

/* guestrx.c's ERASE MOD DATA / REMOVE FIRMWARE state: Overtone has neither (never held for them) */
int smp_er_lock D_ = 0, smp_er_req D_ = 0, smp_er_mode D_ = 0, smp_er_state D_ = 0;
