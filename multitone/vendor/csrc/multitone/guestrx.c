/* RIFT (Multitone, 2026-12-10): dn2-wishes' guest receiver, its file as Wishes has it but for three switches cpage.py sets
 * for RIFT: MT_RX_NUMBER (INFO's word 13, the registry number: 4), MT_RX_NO_PAUSE (no install pause box: the ip_* calls
 * are empty), MT_RX_NO_HEALTHY. RESTART follows RIFT's REMOTE CONTROL (RIFT SETTINGS, csrc/jump/jump.c set_remote), as
 * Wishes'; MT_RX_REMOTE (a fixed permission) is not set.
 * RIFT's healthy report stays its own (csrc/sampler/mtguest.c): MT_RX_NO_HEALTHY leaves this file's out.
 *
 * Multitone in Wishes (docs/design/multitone/multiboot.md, "Stage 1"; s1.h): the guest receiver and the healthy report.
 * In Wishes' page-renderer chunk (dnfw.waverider.cpage), from link.c's SysEx router hook and normal.c's healthy().
 *
 * The receiver writes a firmware's OS container into a slot of Multitone's +Drive range, for stage 1 to boot:
 *   F0 00 20 3C 7D 03 <pack7 body> F7, USB only (7D 00 the probe, 7D 01 the sample link, 7D 02 SAFE MODE's copy)
 *   request  <u16 seq, u8 cmd, args>        reply  <u16 seq, u8 cmd|0x80, u8 status, data>
 *   1 INFO    -> u32 proto (2: BEGIN2 taken; 3: ROUTE too), u32 receiving (0/1), u32 its slot, u32 next offset,
 *                the root's pick, pending, tries, u32 booted as a guest (1: the kernel booted this firmware), u32 slots
 *                (63)
 *   2 BEGIN   u32 slot (1..63), u32 length, u32 CRC-32, u32 base (0x0112), 32 B name: format v1 (the packed
 *                container). Protocol 4: refused (1, reason V1): its MAIN OS cannot be checked here (the receiver
 *                never unpacks); every sender of protocol 2 and later sends BEGIN2
 *   3 WRITE   u32 offset, 512 B (the last: the rest) -> u32 next; one sector a message, in order; the sector just
 *                written may come again (a lost reply)
 *   4 END     -> u32 the CRC-32 read back, u32 the reason; every sector read back from the +Drive, the CRC BEGIN's,
 *                the install checks (protocol 4, below) passed, THEN the header written (last): status 0; a CRC or a
 *                read that fails: status 3; a check that fails: status 1 and its reason; no header either way
 *   5 PICK    u32 slot (0: none) -> the root written: that pick, pending 0, tries 0 (refused for an empty slot)
 *   6 FORGET  u32 slot -> its header zeroed; the root's pick cleared if it was that slot
 *   7 SLOT    u32 slot -> its header sector's first 128 B (a v1 header is 64 B; zeros when empty)
 *   8 BEGIN2  as BEGIN, then u32 img_len, u32 img_crc, u32 nranges, 4 x (u32 off, u32 len, u32 crc): a slot in format
 *                v2 (s1.h struct mt1_slot2: the MAIN OS stored unpacked, then the container's other bytes); length
 *                and CRC are the whole payload's; refused (1) unless s1.h's mt1_slot2_room takes the fields as
 *                stage 1 does (a guest: mt1_slot2_room_rt, with the booting stage 1's limits, its services entry
 *                MT_SV_LIMITS; 2026-12-12). WRITE and END as for BEGIN; END writes the v2 header.
 *   9 ROUTE   u32 flags -> the root's MT1_ROOT_NOBS bit set as flags' bit 0 (1: stage 1 chains without the reset when
 *                the guest allows it, docs/design/multitone/multitone-nobs.md; 0: the reset route), its other fields kept
 *                (protocol 3; the nobs branch alone had it as 8, which BEGIN2 already was). Bit 0 set (the jump) is taken
 *                only under a stage 1 that decides early (nobs2 B2, docs/design/multitone/nobs2.md 2.7 and 9: its jump
 *                runs before stock starts, the card handed over IDLE); anything else answers status 5 (NOT EARLY),
 *                the root unchanged: an older stage 1 jumped late and wiped the +Drive (2026-11-27). Wishes as a
 *                guest knows it from the kernel's head at MT_LOAD: mt_head.spare bit MT_HEAD_EARLY (stage 1 built
 *                since 2026-11-29), or mt_head.build one of rx_early_builds (ba801720, in the flash then); Wishes
 *                flashed as the OS (no stage 1): 5. 0 (the reset route) is always taken
 *   INFO's 12th word (protocol 3): the root's flags (MT1_ROOT_NOBS)
 *  Protocol 4 (docs/design/multitone/format-guard.md, section 9): the install checks. BEGIN and BEGIN2 answer a u32
 *  reason after the status (0 when taken; code << 8 | index, fgsites.h MT_RX_*: SLOT 9, BASE 10, ROOM 11, V1 1),
 *  END after the CRC. END's read-back checks, sector by sector as it reads (no other read, no unpacking), the bytes
 *  it stores: the container's header (HEADER: ELE3, a section count of 1..16 inside range 0; PRODUCT 52; VERSION
 *  " 1.12" at 0x13), the image's entry (ENTRY: even, inside the image), every site the kernel patches and the format
 *  guard's anchors (SITE, ANCHOR: fgsites.h, stock 1.12's bytes), and the DNFW area after stock's 3,196,288 B (RAM:
 *  no CODE chunk inside Multitone's RAM 0x47800000..0x47F10000; index 1..16 the CODE chunk, 0x81.. an area that
 *  cannot be read).
 *  10 RESTART none -> status 0, then our soft reset 200 ms later (mt_rx_poll, the UI task: the reply is out first);
 *                the DN2 then boots as at power-on (stage 1, the root's pick). Refused (1) while an install is open
 *                or when Wishes' REMOTE CONTROL (USB CONFIG) is OFF; stage 1 reads that setting from Wishes' WSET
 *                sector and refuses when it is missing or invalid (the User, 2026-11-27: "enabled when remote
 *                control is on, for Wishes and Multitone"). Older builds answer 2 (unknown command).
 *  11 LOCK  (protocol 5, docs/design/multitone/lock.md) kind, state, bank, count, n...: kept here, run by the UI
 *                task (mt_rx_poll: stock 1.12's own protection setters), which sends the reply (lock_run below)
 *  12 ERASE, 13 ERASE STATUS (protocol 6, docs/design/multitone/erase-split2.md): the request record MTER scheduled
 *                or cancelled, the records read; INFO answers 16 words (12 capabilities, 13 the registry number,
 *                14 the device's sectors, 15 the pending request's op)
 *  14 NOTE  (protocol 7, the User 2026-11-29: "we should have comment/name for slots") u32 slot, then 0..32
 *                bytes of text (up to the first NUL, stored as sent: readers show a byte outside 0x20..0x7E
 *                as '?') -> the slot's note
 *                record (MTNT below) rewritten in its header sector, nothing else of the sector changed; no text: the
 *                record zeroed (no note). Refused (1) for a slot without a valid header and while an install is open;
 *                3: the read or the write failed. BEGIN2 takes the install's note too: 32 bytes after desc_off (args
 *                112..143, NUL padded; send desc_off 0xFFFFFFFF for a firmware without a descriptor), written by END
 *                with the header. INFO's capabilities bit 3: NOTE.
 *  The note record (MTNT), the header sector's bytes 192..255 (SLOT part 1's second half): 0 'MTNT' | 4 u16 layout 1 |
 *                6 u16 the text's length (1..32) | 8 the text | zeros to 60 | 60 CRC-32 of 0..59. Outside both
 *                CRCs stage 1 checks (the header's 0..127, the MTID record 128..191): a note never decides a boot.
 *                BEGIN and FORGET zero the whole sector (no note); a slot written before protocol 7 has zeros here
 *                (no note).
 *  16 SIDECAR (2026-12-10, the Multitone repository's spec/sample-sidecar.md 6.1) u8 place (0..128), u16 offset -> u8
 *                state (0 current, 1 none, 2 stale, 3 the slot empty, 4 does not read), u32 L, then up to 128 bytes of
 *                place's sidecar from offset (current or stale); 1: a place above 128; 3: a read failed. INFO's
 *                capabilities bit 5 (Wishes; stage 1 answers it without the bit, see RX_CAPS). No protocol bump: an older
 *                receiver answers 2. Stage 1's kernel has no room for it: its debug chunk answers it before the kernel's
 *                receiver sees it (s1sp.c), the same code (sidecar.c).
 *  15 LOG   (the User, 2026-11-30: the header recorder, MTHL below) u32 part (0..3) -> the recorder's sector, bytes
 *                128 x part .. + 127; 1: a part above 3 or the read failed (as SLOT). INFO's capabilities bit 4. No protocol
 *                bump: an older receiver answers 2 (unknown command).
 * Status 4: no +Drive, or ERASE MOD DATA under way (stage 1: its decision not taken yet). Only Multitone's range
 * (s1.h) is ever written here. Stage 1 answers ROUTE as Wishes does (it owns the root).
 *
 * mt_healthy (from normal.c's healthy(), after 30 s of UI): when this firmware was booted by the kernel (its head at
 * MT_LOAD, its state "booted"), the root's pending and tries are cleared: stage 1 keeps booting this pick.
 *
 * Stage 1 (stock 1.12 + the Multitone kernel) answers the same protocol with this same code: s1rx.c defines
 * MT_RX_STAGE1 and includes this file into the kernel chunk. There, no ERASE MOD DATA exists (its "held" is s1rx.c's:
 * the decision point not passed yet), INFO's booted-as-a-guest and healthy words are 0, and mt_healthy is left out.
 * Without MT_RX_STAGE1 (Wishes' page-renderer chunk) the code is exactly what it was.
 *
 * A PICK and the working project (the shared-data plan 6.2, 2026-11-26): the receiver runs in the MIDI task and never
 * asks anything on screen, and a PICK never restarts: it takes effect at the next power-on (the smallest safe
 * behaviour, in Wishes and in stage 1). Nothing is lost by it: the working project stays as stock writes it at
 * power-off, and the next firmware's boot check (csrc/mtdata/boot112.c: the hold, then LOAD / NEW) keeps it untouched
 * on the +Drive when that firmware cannot open it. Stage 1's PLAY menu (menu.c) relies on the same: it runs at the
 * decision point, before stock's UI, so nothing can be asked there either, and nothing needs to be. */

#include "s1.h"
#include "guest.h"
#include "fgsites.h"
#include "../safemode/stock7.h"

typedef uint32_t u32;
typedef uint8_t u8;

#define MT_READ   ((int (*)(u32, u32, void *))0x4012C87Au)
#define MT_WRITE  ((int (*)(u32, u32, const void *))0x4012CA60u)
#define MT_READY  (*(volatile u32 *)0x4461C68Cu)
#define MT_DEV_SECTORS (*(volatile u32 *)0x4461C6B0u)
#define MT_SEND(buf, n) ((int (*)(const u8 *, u32, void *, u32))0x401236D2u)(buf, n, 0, 2u)
static volatile u32 rx_busy __attribute__((section(".data"))) = 0;         /* mt_rx at work (the MIDI task) */
static volatile u32 rx_forgetting __attribute__((section(".data"))) = 0;   /* mt_forget at work (the UI task) */
#ifdef MT_RX_STAGE1
#define RX_HELD()     (mt1_rx_held() || rx_forgetting)  /* (s1rx.c) stage 1's decision not taken yet; a FORGET */
#define RX_GUEST()    0u
#define RX_REMOTE()   rx_remote_wset()                    /* Wishes' REMOTE CONTROL, read from its WSET sector */
#define RX_HL_STATE   0u
#define RX_HL_CALLS   0u
#define RX_NUMBER     0u                                  /* INFO word 13: the registry number answering (stock 1.12) */
#else
extern int smp_er_lock;                          /* ERASE MOD DATA under way (erase.c) */
extern int smp_er_req, smp_er_mode, smp_er_state; /* (erase.c, eraseall.c) REMOVE FIRMWARE asked or under way */
/* held (status 4): an erase that locks (ERASE MOD DATA, ERASE ALL MOD DATA), and REMOVE FIRMWARE from its request
 * (link 71: smp_er_req 3) through its FORGET (mt_forget) to the end of its erase and read-back (mode 2, state 1 or 2):
 * a 7D 03 write to the slot being removed is never interleaved with it */
#define RX_HELD()     (smp_er_lock || rx_forgetting || smp_er_req == 3 \
                       || (smp_er_mode == 2 && (smp_er_state == 1 || smp_er_state == 2)))
#define RX_GUEST()    booted_as_guest()
#ifdef MT_RX_REMOTE
#define RX_REMOTE()   (MT_RX_REMOTE)                      /* RIFT: its own permission (cpage.py) */
#else
extern u8 set_remote;                            /* (csrc/jump/jump.c) REMOTE CONTROL in USB CONFIG: 1 ON, 0 OFF */
#define RX_REMOTE()   (set_remote != 0u)
#endif
#ifdef MT_RX_NO_HEALTHY                          /* RIFT: INFO's healthy words are mtguest.c's report (the same codes) */
extern u32 mtg_state, mtg_calls;
#define RX_HL_STATE   mtg_state
#define RX_HL_CALLS   mtg_calls
#else
#define RX_HL_STATE   hl_state
#define RX_HL_CALLS   hl_calls
#endif
#ifdef MT_RX_NUMBER
#define RX_NUMBER     MT_RX_NUMBER                        /* RIFT: 4 */
#else
#define RX_NUMBER     3u                                  /* (Wishes) */
#endif
#endif
/* INFO word 12, the capabilities (erase-split2.md 2.1): bit 0 LOCK; bit 1 ERASE scheduling where stage 1 runs the
 * request at the next power-on (stage 1 itself; Wishes booted as its guest; a Wishes flashed as the OS answers 0:
 * no stage 1 would run it); bit 2 (identity records) 0: no MTID record is written yet; bit 3 NOTE (14, protocol 7);
 * bit 4 LOG (15, the header recorder, 2026-11-30: no protocol bump, an older receiver answers 2); bit 5 SIDECAR (16,
 * the sample sidecar, 2026-12-10: no protocol bump; Wishes sets it only when stage 1's services offer it,
 * csrc/mtdata/services.h). Stage 1 answers SIDECAR from its debug chunk (s1sp.c) and keeps
 * 31 here: its kernel stays byte for byte as it was (16 B left; a changed constant moved its jump table onto a word
 * the ColdFire check refuses), so a host asks SIDECAR itself and takes status 2 as "none" */
#ifdef MT_RX_STAGE1
#define RX_CAPS       31u                                 /* (SIDECAR is answered by the debug chunk: s1sp.c) */
#else
#define RX_CAPS       ((booted_as_guest() ? 31u : 29u) | (mt_sv(MT_SV_SP_CMD) ? 32u : 0u))   /* SIDECAR: the services' */
#endif

/* ROUTE's status when flags ask for the jump (MT1_ROOT_NOBS) and the stage 1 in the flash does not decide early (or
 * Wishes is not its guest): 5. Stage 1 itself takes it when built with the early decision (MT1_EARLY) */
#define RX_NOT_EARLY 5u
#ifdef MT_RX_STAGE1
#ifdef MT1_EARLY
#define RX_EARLY()    1u
#else
#define RX_EARLY()    0u
#endif
#else
#define RX_EARLY()    rx_early()
#endif

#define PROTO   7u                               /* 5: LOCK (11); 6: ERASE (12) and ERASE STATUS (13), INFO 16 words;
                                                    7: NOTE (14), BEGIN2's note */
#define RQ_MAX  520u                             /* the largest request: WRITE, 3 + 4 + 512 B (BEGIN2 147, LOCK 147) */
#define SLOT_HDR 128u

static u8 sec[512] __attribute__((aligned(16)));             /* BSS: stock's DMA fills it, never the image */
static u8 rq[RQ_MAX] __attribute__((section(".data")));
#ifdef MT_RX_STAGE1
#define RP_MAX (4u + SLOT_HDR)
#else
#include "../mtdata/services.h"                  /* SIDECAR through Multitone's services (svstub.c) */
#define RP_MAX (4u + 5u + MT_SP_CHUNK)                    /* SIDECAR (16): the state, L, 128 bytes */
#endif
static u8 rp[RP_MAX] __attribute__((section(".data")));
static u8 tx[8u + RP_MAX * 8u / 7u + 8u] __attribute__((section(".data")));
static u32 rx_on __attribute__((section(".data"))) = 0, rx_slot __attribute__((section(".data"))) = 0;
static u32 rx_next __attribute__((section(".data"))) = 0, rx_len __attribute__((section(".data"))) = 0;
static u32 rx_crc __attribute__((section(".data"))) = 0;
static u8 rx_id[64] __attribute__((section(".data"))) = {0};       /* the slot's MTID (END: id_end) */
static u8 rx_note[32] __attribute__((section(".data"))) = {0};     /* BEGIN2's note (END writes its MTNT record) */
#define NOTE_AT   192u                           /* the note record in the header sector */
#define NOTE_MAX  32u                            /* its text, at most (layout 1) */
static struct mt1_slot2 rx_h2 __attribute__((section(".data"), aligned(4)));   /* BEGIN2's fields */
static const u8 sx[6] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x03};
#if !defined(MT_RX_STAGE1) && !defined(MT_RX_NO_HEALTHY)   /* (RIFT: mtguest.c's mtg_state, mtg_calls) */
/* what mt_healthy did (INFO's 10th and 11th words): 0 not run, 1 not booted as a guest, 2 no +Drive or ERASE MOD DATA,
 * 3 the root not read, 4 nothing pending, 5 the root written (pending 0, tries 0), 6 the write failed; and its calls */
static u32 hl_state __attribute__((section(".data"))) = 0, hl_calls __attribute__((section(".data"))) = 0;
#endif

static u32 unpack7(const u8 *src, u32 n, u8 *dst, u32 room)
{
    u32 out = 0;
    for (u32 i = 0; i < n; i += 8) {
        u8 top = src[i];
        for (u32 k = 0; k < 7 && i + 1 + k < n; k++) {
            if (out >= room)
                return out;
            dst[out++] = (u8)(src[i + 1 + k] | ((top << (k + 1)) & 0x80));
        }
    }
    return out;
}

static u32 pack7(const u8 *src, u32 n, u8 *dst)
{
    u32 out = 0;
    while (n) {
        u8 *head = dst + out++;
        u8 top = 0;
        for (int k = 0; k < 7 && n; k++, n--) {
            u8 b = *src++;
            if (b & 0x80)
                top |= (u8)(0x40 >> k);
            dst[out++] = b & 0x7F;
        }
        *head = top;
    }
    return out;
}

static u32 crc(const void *p, u32 n)
{
    return ~s7_crc_more(0xFFFFFFFFu, (const u8 *)p, n);
}

static int drive_ok(void)
{
    return MT_READY && MT_DEV_SECTORS >= MT1_DRV_END;
}

/* RESTART (10): asked at 132 MHz DMA-timer ticks; our soft reset once 200 ms have passed (the reply sent) */
#define RX_DTCN0        (*(volatile const u32 *)0xFC07000Cu)  /* DMA timer 0, 132 MHz, free running */
#define RX_RESTART_WAIT (132000000u / 5u)                     /* 200 ms */
static volatile u32 rx_restart __attribute__((section(".data"))) = 0, rx_restart_at __attribute__((section(".data"))) = 0;

#ifdef MT_RX_STAGE1
/* Wishes' settings sector (csrc/jump/jump.c: WSET_SECTOR, WSET_MAGIC, WSET_VERSION, SET_REMOTE_OFF, set_check):
 * REMOTE CONTROL is ON only when the sector is valid and its OFF bit is clear (never set: refused) */
static int rx_remote_wset(void)
{
    const u32 *w = (const u32 *)sec;
    if (MT_READ(0x5FFD00u, 512u, sec))
        return 0;
    return w[0] == 0x57534554u && w[1] == 1u && w[3] == (~w[0] ^ w[1] ^ w[2]) && (w[2] & 2u) == 0u;
}
#endif

static void zero_sec(void)
{
    for (u32 i = 0; i < 512u; i++)
        sec[i] = 0;
}

static int root_get(struct mt1_root *r)
{
    if (MT_READ(MT1_DRV_BASE, 512u, sec))
        return -1;
    for (u32 i = 0; i < sizeof *r; i++)
        ((u8 *)r)[i] = sec[i];
    if (r->magic == MT1_MAGIC_ROOT && r->version == MT1_VERSION && r->crc == crc(r, sizeof *r - 4u))
        return 0;
    for (u32 i = 0; i < sizeof *r / 4u; i++)    /* none yet (or broken): a fresh root, nothing picked */
        ((u32 *)r)[i] = 0;
    r->magic = MT1_MAGIC_ROOT;
    r->version = MT1_VERSION;
    return 0;
}

static int root_put(struct mt1_root *r)
{
    r->crc = crc(r, sizeof *r - 4u);
    zero_sec();
    for (u32 i = 0; i < sizeof *r; i++)
        sec[i] = ((const u8 *)r)[i];
    return MT_WRITE(MT1_DRV_BASE, 512u, sec);
}

static void note_make(u8 *out, const u8 *t, u32 n);

/* slot SLOT's header sector: VALID 1 the v2 header, its MTID record and its note (format v1 is refused at BEGIN since
 * protocol 4: no v1 header is written any more); 0 zeros */
static int slot_header(u32 slot, int valid)
{
    zero_sec();
    if (valid) {                                 /* (only BEGIN2 opens an install: format v2) */
        struct mt1_slot2 h;
        for (u32 i = 0; i < sizeof h / 4u; i++)     /* (a word loop: no memcpy in this chunk) */
            ((u32 *)&h)[i] = ((const u32 *)&rx_h2)[i];
        h.magic = MT1_MAGIC_SLOT;
        h.version = MT1_VERSION2;
        for (u32 i = 0; i < 32u; i++)            /* the free-text name is gone (2026-11-28): the identity is MTID */
            h.name[i] = 0;
        h.crc2 = crc(&h, sizeof h - 4u);
        for (u32 i = 0; i < sizeof h; i++)
            sec[i] = ((const u8 *)&h)[i];
        for (u32 i = 0; i < 64u; i++)
            sec[128 + i] = rx_id[i];
        note_make(sec + NOTE_AT, rx_note, NOTE_MAX);
    }
    return MT_WRITE(MT1_SLOT_SECTOR(slot), 512u, sec);
}

/* a v2 header's room as the stage 1 that runs this receiver takes it: stage 1's own receiver (s1rx.c, the kernel
 * chunk) its compiled limits; a guest's the booting stage 1's (s1.h mt1_slot2_room_rt: its services entry
 * MT_SV_LIMITS, else the compiled values; 2026-12-12) */
#ifdef MT1_KERNEL
#define RX_ROOM(h) mt1_slot2_room(h)
#else
static u32 rx_room(const struct mt1_slot2 *h) __attribute__((noinline));
static u32 rx_room(const struct mt1_slot2 *h)   /* (one copy for the two callers: Wishes' USB image is near 2 MiB) */
{
    return mt1_slot2_room_rt(h);
}
#define RX_ROOM(h) rx_room(h)
#endif

static int slot_valid(u32 slot)
{
    if (slot == 0 || slot >= MT_SLOTS || MT_READ(MT1_SLOT_SECTOR(slot), 512u, sec))
        return 0;
    const struct mt1_slot *h = (const struct mt1_slot *)sec;
    const struct mt1_slot2 *h2 = (const struct mt1_slot2 *)sec;
    if (h->magic != MT1_MAGIC_SLOT)
        return 0;
    if (h->version == MT1_VERSION)
        return h->crc == crc(h, sizeof *h - 4u);
    return h->version == MT1_VERSION2 && h2->crc2 == crc(h2, sizeof *h2 - 4u) && RX_ROOM(h2) != 0;
}

/* --- the header recorder (MTHL, the User 2026-11-30; hlrec.h, docs/design/multitone/hdrlog.md) -------------------
 * Every time this receiver is about to clear a slot's header (BEGIN 2, BEGIN2 8, FORGET 6, REMOVE FIRMWARE's FORGET
 * 0x46) or write it (END 4), hl_log first appends an entry to the ring in sector HL_SECTOR; then the header is
 * written. A recorder that fails never changes the command. Wishes records here (hlrec.h, with `sec`: the callers
 * rebuild it after, under the receiver's sharing rule); stage 1's kernel has no room, so its hl_log (s1rx.c) calls the
 * debug chunk's copy of hlrec.h. */
#ifdef MT_RX_STAGE1
#define HL_SECTOR  (MT1_DRV_BASE + 0xE0u)        /* (hlrec.h's) */
#define HL_REMOVE  0x46u
#define HL_FORGET(f) 6u                          /* (no REMOVE FIRMWARE in stage 1) */
static void hl_log(u32 cmd, u32 slot);           /* s1rx.c: through the debug chunk's head */
#else
#include "hlrec.h"
#define HL_FORGET(f) ((f) == 2 ? HL_REMOVE : 6u)
static u32 booted_as_guest(void);
u32 mt_booted_slot(void);

/* CMD on SLOT; the request's seq from rq (0 for REMOVE FIRMWARE: no request) */
static void hl_log(u32 cmd, u32 slot)
{
    hl_record(sec, cmd, slot, cmd == HL_REMOVE ? 0u : (u32)rq[0] << 8 | rq[1],
              (booted_as_guest() ? 2u : 3u) << 24 | RX_NUMBER << 16 | (mt_booted_slot() & 0xFFu) << 8);
}
#endif


/* the note record (MTNT) of the text at T (up to N bytes, NOTE_MAX at most, to the first NUL) into OUT (64 B): zeros
 * when the text is empty */
static void note_make(u8 *out, const u8 *t, u32 n)
{
    u32 len = 0;
    for (u32 i = 0; i < 64u; i++)
        out[i] = 0;
    while (len < n && len < NOTE_MAX && t[len])
        len++;
    if (!len)
        return;
    s7_put32(out, 0x4D544E54u);                  /* 'MTNT' */
    out[5] = 1u;
    out[7] = (u8)len;
    for (u32 i = 0; i < len; i++)
        out[8 + i] = t[i];
    s7_put32(out + 60, crc(out, 60u));
}

/* NOTE (14): slot A's note rewritten from the request's text -> the status */
static u32 cmd_note(u32 n)
{
    u32 slot = n >= 7u ? s7_get32(rq + 3) : 0u;
    if (rx_on || !slot_valid(slot))
        return 1;                                /* (slot_valid read the header sector into sec) */
    note_make(sec + NOTE_AT, rq + 7, n - 7u);
    return MT_WRITE(MT1_SLOT_SECTOR(slot), 512u, sec) ? 3u : 0u;
}

/* --- the install checks (protocol 4, fgsites.h): on the v2 payload as END reads it back, a sector at a time --- */
#define CK_STOCK_LEN  3196288u                   /* stock 1.12's MAIN OS: a DNFW area follows (dnfw.patch.area) */
#define CK_CODES      16u
static const u8 ck_version[9] = {0x20, 0x31, 0x2E, 0x31, 0x32, 0, 0, 0, 0};   /* " 1.12" at the header's 0x13 */
static u32 rx_why __attribute__((section(".data"))) = 0;    /* the last BEGIN / END's reason (MT_RX_WHY) */
static u8 ck_head[0x20] __attribute__((section(".data"))) = {0};
static u8 ck_entry[4] __attribute__((section(".data"))) = {0};
static u8 ck_area[12] __attribute__((section(".data"))) = {0};
static u8 ck_dir[12] __attribute__((section(".data"))) = {0};
static u8 ck_code[CK_CODES][12] __attribute__((section(".data"))) = {{0}};
static u32 ck_code_at[CK_CODES] __attribute__((section(".data"))) = {0};
static u32 ck_st __attribute__((section(".data"))) = 0, ck_dk __attribute__((section(".data"))) = 0;
static u32 ck_count __attribute__((section(".data"))) = 0, ck_ncode __attribute__((section(".data"))) = 0;
static u32 ck_ndone __attribute__((section(".data"))) = 0;
enum { CK_AREA_HEAD = 0, CK_AREA_DIR = 1, CK_AREA_DONE = 2 };

static void ck_fail(u32 why)
{
    if (!rx_why)
        rx_why = why;                           /* (the first one found) */
}

/* the bytes of [AT, AT + LEN) in this sector (payload offset O, N bytes in sec) into DST -> 1 when its last byte is
 * in this sector */
static int ck_grab(u32 o, u32 n, u32 at, u32 len, u8 *dst)
{
    u32 lo = at > o ? at : o, hi = at + len < o + n ? at + len : o + n;
    for (u32 x = lo; x < hi; x++)
        dst[x - at] = sec[x - o];
    return at + len > o && at + len <= o + n;
}

static void ck_start(void)
{
    const struct mt1_slot2 *h = &rx_h2;
    rx_why = 0;
    ck_st = h->img_len > CK_STOCK_LEN ? CK_AREA_HEAD : CK_AREA_DONE;
    ck_dk = ck_count = ck_ncode = ck_ndone = 0;
    if (ck_st == CK_AREA_HEAD && h->img_len - CK_STOCK_LEN < 12u)
        ck_fail(MT_RX_WHY(MT_RX_RAM, 0x81));
    for (u32 k = 0; k < MT_FG_SITES; k++)
        if (mt_fg_sites[k].va - MT_IMAGE + mt_fg_sites[k].len > h->img_len)
            ck_fail(mt_fg_sites[k].why);
}

/* a CODE chunk's header (load, length, BSS) read: inside Multitone's RAM -> RAM, its index */
static void ck_code_check(u32 j)
{
    u32 load = s7_get32(ck_code[j]), len = s7_get32(ck_code[j] + 4) + s7_get32(ck_code[j] + 8);
    if (load < MT_TOP && (load >= MT_WIN || len > MT_WIN - load))
        ck_fail(MT_RX_WHY(MT_RX_RAM, j + 1u));
}

/* the DNFW area: its head, its directory (entry by entry), then each CODE chunk's header (in order) */
static void ck_area_sector(u32 o, u32 n)
{
    u32 a = CK_STOCK_LEN, end = rx_h2.img_len;
    if (ck_st == CK_AREA_HEAD && ck_grab(o, n, a, 12u, ck_area)) {
        ck_count = s7_get32(ck_area + 8);
        if (s7_get32(ck_area) != 0x444E4657u)                    /* not a DNFW area: no chunk is loaded from it */
            ck_st = CK_AREA_DONE;
        else if (ck_count > 64u || 12u + 12u * ck_count > end - a || s7_get32(ck_area + 4) > end - a)
            ck_st = CK_AREA_DONE, ck_fail(MT_RX_WHY(MT_RX_RAM, 0x82));
        else
            ck_st = CK_AREA_DIR;
    }
    while (ck_st == CK_AREA_DIR && ck_dk < ck_count) {
        if (!ck_grab(o, n, a + 12u + 12u * ck_dk, 12u, ck_dir))
            break;
        if (s7_get32(ck_dir) == 0x434F4445u) {                   /* 'CODE' */
            u32 off = s7_get32(ck_dir + 4), at = a + off;
            if (ck_ncode >= CK_CODES || off > end - a || 12u > end - at || s7_get32(ck_dir + 8) < 12u || at < o)
                ck_fail(MT_RX_WHY(MT_RX_RAM, 0x83));
            else
                ck_code_at[ck_ncode++] = at;
        }
        ck_dk++;
    }
    if (ck_st == CK_AREA_DIR && ck_dk >= ck_count)
        ck_st = CK_AREA_DONE;
    for (u32 j = 0; j < ck_ncode; j++)
        if (!(ck_ndone >> j & 1u) && ck_grab(o, n, ck_code_at[j], 12u, ck_code[j])) {
            ck_ndone |= 1u << j;
            ck_code_check(j);
        }
}

/* one sector of the payload (offset O, N bytes in sec) */
static void ck_sector(u32 o, u32 n)
{
    const struct mt1_slot2 *h = &rx_h2;
    u32 p0 = MT1_V2_RNG(h->img_len);             /* range 0: the container's first bytes (its ELE3 header) */
    if (ck_grab(o, n, 0, 4u, ck_entry)) {
        u32 e = s7_get32(ck_entry);
        if ((e & 1u) || e < MT_IMAGE + 4u || e - MT_IMAGE >= h->img_len)
            ck_fail(MT_RX_WHY(MT_RX_ENTRY, 1));
    }
    for (u32 k = 0; k < MT_FG_SITES; k++) {
        const struct mt_fgsite *f = &mt_fg_sites[k];
        u32 at = f->va - MT_IMAGE;
        u32 lo = at > o ? at : o, hi = at + f->len < o + n ? at + f->len : o + n;
        for (u32 x = lo; x < hi; x++)
            if (sec[x - o] != mt_fg_byte(f->at + (x - at)))
                ck_fail(f->why);
    }
    if (ck_grab(o, n, p0, 0x20u, ck_head)) {
        u32 count = s7_get32(ck_head + 0x1C);
        if (s7_get32(ck_head) != 0x454C4533u || count == 0 || count > 16u || 0x20u + 16u * count > h->r[0].len)
            ck_fail(MT_RX_WHY(MT_RX_HEADER, 1));
        if (s7_get32(ck_head + 4) != 52u)
            ck_fail(MT_RX_WHY(MT_RX_PRODUCT, 1));
        for (u32 i = 0; i < sizeof ck_version; i++)
            if (ck_head[0x13 + i] != ck_version[i])
                ck_fail(MT_RX_WHY(MT_RX_VERSION, 1));
    }
    if (ck_st != CK_AREA_DONE || ck_ndone != (1u << ck_ncode) - 1u)
        ck_area_sector(o, n);
}

/* after the last sector: a window never completed (an area that runs past the image) */
static void ck_end(void)
{
    if (ck_st != CK_AREA_DONE || ck_ndone != (1u << ck_ncode) - 1u)
        ck_fail(MT_RX_WHY(MT_RX_RAM, 0x84));
}

/* --- the slot's identity (protocol 6, erase-split2.md 2.5; the User, 2026-11-28: the free-text name goes, the
 * identity is the firmware's own MTFW descriptor): BEGIN2's optional u32 desc_off (args 108) names the descriptor in
 * the image; END's read-back takes it as it streams (no other read) and checks, in this order, the first failure its
 * IDENT reason's index: 1 magic 'MTFW', 2 layout 1 or 2, 3 size 76..2140, 4 inside the image, 5 its CRC-32, 6 number
 * at most 0x3FFF, 7 brand and name the registry's for numbers 0..3, 8 number not 0 (line 0 is Multitone's stage 1,
 * stock 1.12 + the kernel: the OS of the flash, never a slot's firmware; the User, 2026-11-28: "we should actually
 * refuse such image"; plain stock 1.12 carries no descriptor and still installs). Taken: the MTID record (64 B: 'MTID', layout 1,
 * size 64, the 40-byte body, at 48 the build date "YYYY-MM-DD" from a layout-2 descriptor's last 12 bytes before its
 * CRC, else zeros, at 60 its CRC) at the header sector's bytes 128..191; SLOT part 1 returns them. --- */
#define ID_NONE 0xFFFFFFFFu
static u32 id_off __attribute__((section(".data"))) = ID_NONE;
static u32 id_size __attribute__((section(".data"))) = 0, id_crc __attribute__((section(".data"))) = 0;
static u32 id_next __attribute__((section(".data"))) = 0, id_have __attribute__((section(".data"))) = 0;
static u8 id_head[8] __attribute__((section(".data"))) = {0};
static u8 id_body[40] __attribute__((section(".data"))) = {0};
static u8 id_cw[4] __attribute__((section(".data"))) = {0};
static u8 id_date[12] __attribute__((section(".data"))) = {0};
static const char id_reg[4][2][16] = {{"Elektron", "DN2"}, {"w0ts", "Multitone"}, {"De-Pattern", "dn2mk2"},
                                      {"w0ts", "Wishes"}};

static void id_start(void)
{
    id_size = id_have = 0;
    id_crc = 0xFFFFFFFFu;
    id_next = id_off;
    for (u32 i = 0; i < 64u; i++)
        rx_id[i] = 0;
}

static u32 id_layout(void)
{
    return (u32)id_head[4] << 8 | id_head[5];
}

/* one sector of the payload (offset O, N bytes in sec): the descriptor's bytes as they pass */
static void id_sector(u32 o, u32 n)
{
    u32 img = rx_h2.img_len, d = id_off;
    if (d == ID_NONE || o >= img)
        return;
    if (o + n > img)
        n = img - o;
    if (!(id_have & 1u) && ck_grab(o, n, d, 8u, id_head)) {
        id_have |= 1u;
        id_size = (u32)id_head[6] << 8 | id_head[7];
    }
    u32 ok_size = (id_have & 1u) && id_size >= 76u && id_size <= 2140u;
    u32 lim = !(id_have & 1u) ? 8u : ok_size ? id_size - 4u : 0u;
    u32 hi = d + lim < o + n ? d + lim : o + n;
    if (id_next >= o && id_next < hi) {
        id_crc = s7_crc_more(id_crc, sec + (id_next - o), hi - id_next);
        id_next = hi;
    }
    if (!ok_size)
        return;
    if (!(id_have & 2u) && ck_grab(o, n, d + 8u, 40u, id_body))
        id_have |= 2u;
    if (!(id_have & 4u) && ck_grab(o, n, d + id_size - 4u, 4u, id_cw))
        id_have |= 4u;
    if (id_layout() == 2u && !(id_have & 8u) && ck_grab(o, n, d + id_size - 16u, 12u, id_date))
        id_have |= 8u;
}

/* after the last sector -> 0 taken (rx_id made), else IDENT's index */
static u32 id_end(void)
{
    u32 d = id_off, img = rx_h2.img_len;
    if (d == ID_NONE)
        return 0;
    if (!(id_have & 1u) || s7_get32(id_head) != 0x4D544657u)               /* 'MTFW' */
        return 1;
    if (id_layout() != 1u && id_layout() != 2u)
        return 2;
    if (id_size < 76u || id_size > 2140u)
        return 3;
    if (d > img || id_size > img - d)
        return 4;
    if (!(id_have & 6u) || (id_have & 6u) != 6u || id_next != d + id_size - 4u || ~id_crc != s7_get32(id_cw))
        return 5;
    u32 number = (u32)id_body[0] << 8 | id_body[1];
    if (number > 0x3FFFu)
        return 6;
    if (number < 4u)
        for (u32 i = 0; i < 16u; i++)
            if (id_body[8 + i] != (u8)id_reg[number][0][i] || id_body[24 + i] != (u8)id_reg[number][1][i])
                return 7;
    if (number == 0u)
        return 8;
    s7_put32(rx_id, 0x4D544944u);                                            /* 'MTID' */
    rx_id[5] = 1u;
    rx_id[7] = 64u;
    for (u32 i = 0; i < 40u; i++)
        rx_id[8 + i] = id_body[i];
    for (u32 i = 0; i < 10u && id_layout() == 2u && (id_have & 8u); i++)
        rx_id[48 + i] = id_date[i];
    s7_put32(rx_id + 60, crc(rx_id, 60u));
    return 0;
}

/* every stored sector read back: -> the payload's CRC-32 (and the install checks into rx_why) */
static u32 read_back(int *fail)
{
    u32 c = 0xFFFFFFFFu, left = rx_len, first = MT1_SLOT_SECTOR(rx_slot) + 1u;
    *fail = 0;
    ck_start();
    id_start();
    for (u32 s = 0; left; s++) {
        if (MT_READ(first + s, 512u, sec)) {
            *fail = 1;
            return 0;
        }
        u32 n = left < 512u ? left : 512u;
        c = s7_crc_more(c, sec, n);
        ck_sector(s * 512u, n);
        id_sector(s * 512u, n);
        left -= n;
    }
    ck_end();
    u32 k = id_end();
    if (k)
        ck_fail(MT_RX_WHY(MT_RX_IDENT, k));
    return ~c;
}

static u32 do_write(const u8 *a, u32 n, u8 *st)
{
    u32 at = n >= 7 ? s7_get32(a + 3) : 0xFFFFFFFFu, k = n >= 7 ? n - 7 : 0;
    u32 want = at < rx_len ? (rx_len - at < 512u ? rx_len - at : 512u) : 0;
    int again = rx_next && at == ((rx_next - 1u) & ~511u);   /* the sector just written, full or the short last one */
    if (!rx_on || (at != rx_next && !again) || at >= rx_len || (at & 511u) || k != want) {
        *st = 1;
        return rx_next;
    }
    for (u32 i = 0; i < 512u; i++)
        sec[i] = i < k ? a[7 + i] : 0;
    if (MT_WRITE(MT1_SLOT_SECTOR(rx_slot) + 1u + at / 512u, 512u, sec)) {
        *st = 3;
        rx_on = 0;
        return rx_next;
    }
    if (!again)
        rx_next = at + k;
    return rx_next;
}

#ifndef MT_RX_STAGE1
static u32 booted_as_guest(void)
{
    const volatile struct mt_head *hd = (const volatile struct mt_head *)MT_LOAD;
    return hd->magic == MT_MAGIC_HEAD && hd->state && hd->state->why == 1u;     /* MT_WHY_BOOTED */
}

/* the stage 1 builds in the field that decide early (nobs2 B2) but predate MT_HEAD_EARLY: their mt_head.build, the
 * CRC-32 dnfw.mods.multitone puts there (the stage-1 MAIN OS and its kernel), read off the cleared file */
static const u32 rx_early_builds[] = {
    0x09A66287u,                                 /* DN2multitone_s1_ba801720_TEST.syx (main ba801720, 2026-11-29) */
};

/* 1: this firmware was booted by a stage 1 that decides early (nobs2 B2: its jump is the early one, the card IDLE).
 * The kernel's head is in its constant span (the RAM guard's), so it is the flash's stage 1's own */
static u32 rx_early(void)
{
    const volatile struct mt_head *hd = (const volatile struct mt_head *)MT_LOAD;
    if (!booted_as_guest())
        return 0;
    if (hd->spare & MT_HEAD_EARLY)
        return 1;
    for (u32 k = 0; k < sizeof rx_early_builds / sizeof rx_early_builds[0]; k++)
        if (hd->build == rx_early_builds[k])
            return 1;
    return 0;
}
#endif

/* BEGIN (V2 0) or BEGIN2 (V2 1); rx_why the reason of a refusal */
static u32 cmd_begin(u32 n, int v2)
{
    rx_on = 0;
    rx_next = 0;
    rx_why = 0;
    if (!v2) {                                   /* protocol 4: format v1 cannot be checked here */
        rx_why = MT_RX_WHY(MT_RX_V1, 1);
        return 1;
    }
    if (n < 3u + 16u + 32u + 12u + 12u * MT1_RANGES) {
        rx_why = MT_RX_WHY(MT_RX_ROOM, 1);
        return 1;
    }
    u32 slot = s7_get32(rq + 3), len = s7_get32(rq + 7), c = s7_get32(rq + 11), base = s7_get32(rq + 15);
    if (slot == 0 || slot >= MT_SLOTS) {
        rx_why = MT_RX_WHY(MT_RX_SLOT, 1);
        return 1;
    }
    if (base != 0x0112u) {
        rx_why = MT_RX_WHY(MT_RX_BASE, 1);
        return 1;
    }
    {
        struct mt1_slot2 *h = &rx_h2;
        for (u32 i = 0; i < sizeof *h / 4u; i++)
            ((u32 *)h)[i] = 0;
        h->base = base;
        h->len = len;
        h->crc = c;
        h->img_len = s7_get32(rq + 51);
        h->img_crc = s7_get32(rq + 55);
        h->nranges = s7_get32(rq + 59);
        for (u32 k = 0; k < MT1_RANGES; k++) {
            h->r[k].off = s7_get32(rq + 63 + 12u * k);
            h->r[k].len = s7_get32(rq + 67 + 12u * k);
            h->r[k].crc = s7_get32(rq + 71 + 12u * k);
        }
        if (!RX_ROOM(h)) {
            rx_why = MT_RX_WHY(MT_RX_ROOM, 2);
            return 1;
        }
        for (u32 k = h->nranges; k < MT1_RANGES; k++)      /* the unused entries stored as zeros */
            h->r[k].off = h->r[k].len = h->r[k].crc = 0;
        id_off = n >= 3u + 108u + 4u ? s7_get32(rq + 111) : ID_NONE;   /* (protocol 6: the MTFW descriptor) */
        for (u32 i = 0; i < NOTE_MAX; i++)                      /* (protocol 7: the note, args 112..) */
            rx_note[i] = 115u + i < n ? rq[115 + i] : 0u;
    }
    rx_slot = slot;
    rx_len = len;
    rx_crc = c;
    hl_log(v2 ? 8u : 2u, slot);        /* the recorder, before the header is cleared */
    if (slot_header(slot, 0))
        return 3;
    rx_on = 1;
    return 0;
}

/* -> the status; *OUT the CRC read back, rx_why the reason of a check that failed (status 1) */
static u32 cmd_end(u32 *out)
{
    int fail;
    u32 st = 0;
    *out = 0;
    rx_why = 0;
    if (!rx_on || rx_next != rx_len)
        st = 1;
    else if (*out = read_back(&fail), fail || *out != rx_crc)
        st = 3;                                  /* (the transfer: before any check's verdict) */
    else if (rx_why)
        st = 1;                                  /* the firmware: refused, no header (BEGIN zeroed it) */
    else if (hl_log(4u, rx_slot), slot_header(rx_slot, 1))   /* the recorder, then the header */
        st = 3;
    if (st == 3)
        rx_why = 0;
    rx_on = 0;
    return st;
}

/* FORGET 1: the host's (7D 03 command 6), 2: REMOVE FIRMWARE's (mt_forget, no request) */
static u32 cmd_pick(u32 slot, int forget)
{
    struct mt1_root r;
    u32 gone = 0;
    if (slot >= MT_SLOTS)
        return 1;
    if (forget) {
        if (slot == 0 || (hl_log(HL_FORGET(forget), slot), slot_header(slot, 0)))   /* the recorder first */
            return slot ? 3 : 1;
        if (root_get(&r) || r.pick != slot)
            return 0;
        slot = 0;
        gone = MT1_ROOT_GONE;                    /* the pick removed: the next power-on asks (SLOT EMPTY) */
    } else if (slot && !slot_valid(slot))
        return 1;
    if (root_get(&r))
        return 3;
    r.spare = (r.spare & ~MT1_ROOT_GONE) | gone; /* (a PICK clears it) */
    r.pick = slot;
    r.pending = 0;
    r.tries = 0;
    r.last_why = 0;
    return root_put(&r) ? 3 : 0;
}


/* --- LOCK (11, protocol 5; docs/design/multitone/lock.md): stock 1.12's own protection setters --------------------
 * request  u32 kind (0 sound, 1 kit, 2 project), u32 state (0, 1), u32 bank (sound, kit 0..7; project 0), u32 count
 *          (1..32), count x u32 n (sound 0..255, kit 0..127, project 0..127) -> no reply here: the request is kept and
 *          the UI task (mt_rx_poll) calls stock's SET for each item, then answers
 * reply    u32 count, count x u8 item: bit 0 the item's bit after, bit 1 stock's query now, bit 7 stock's SET refused
 * status   0 done; 1 refused (bad fields, an install open); 3 stock's bitmap write failed (its valid byte 0); 4 held;
 *          5 done, some items not in the asked state; 6 an earlier LOCK not answered yet
 * Never the toggles, never the range setters, never project slot 128; sector 0x800 is written by stock's writer. */
#define LK_FS()        ((u32 (*)(void))0x4018E0A8u)()          /* the MmcFs singleton */
#define LK_CALL(fn)    ((u32 (*)(u32, u32, u32))(fn))
#define LK_PROJ_QUERY  0x4012D888u                              /* isWriteProtected(fs, slot) */
#define LK_VALID       0x1DE78u                                 /* fs+: the bitmap's valid byte */
#define LK_MAX         32u
static const u32 lk_set[3] = {0x4012EA46u, 0x4013132Eu, 0x4012EB5Cu};   /* SET (fs, id, state): sound, kit, project */
static const u32 lk_base[3] = {0x1DE89u, 0x1DF89u, 0x1DE79u};           /* fs+: each kind's bitmap */
static volatile u32 lk_state __attribute__((section(".data"))) = 0;    /* 1: a request kept for the UI task */
static u32 lk_kind __attribute__((section(".data"))) = 0, lk_on __attribute__((section(".data"))) = 0;
static u32 lk_count __attribute__((section(".data"))) = 0;
static uint16_t lk_ids[LK_MAX] __attribute__((section(".data"))) = {0};
static u8 lk_seq[2] __attribute__((section(".data"))) = {0};
static u8 lk_rp[8u + LK_MAX] __attribute__((section(".data")));
static u8 lk_tx[8u + (8u + LK_MAX) * 8u / 7u + 8u] __attribute__((section(".data")));

/* the receiver's half (the MIDI task): -> 0 kept (the UI task answers), else the status to answer now */
static u32 lock_take(u32 n)
{
    if (lk_state)
        return 6u;
    if (rx_on || n < 19u)
        return 1u;
    u32 kind = s7_get32(rq + 3), on = s7_get32(rq + 7), bank = s7_get32(rq + 11), cnt = s7_get32(rq + 15);
    u32 per = kind == 0u ? 256u : 128u, banks = kind == 2u ? 1u : 8u;
    if (kind > 2u || on > 1u || bank >= banks || cnt == 0u || cnt > LK_MAX || n < 19u + 4u * cnt)
        return 1u;
    for (u32 i = 0; i < cnt; i++) {
        u32 v = s7_get32(rq + 19 + 4u * i);
        if (v >= per)
            return 1u;
        lk_ids[i] = (uint16_t)(bank * per + v);
    }
    lk_kind = kind;
    lk_on = on;
    lk_count = cnt;
    lk_seq[0] = rq[0];
    lk_seq[1] = rq[1];
    lk_state = 1;                                              /* (last: the UI task may run it from here) */
    return 0u;
}

static u32 lock_query(u32 fs, u32 id)
{
    if (lk_kind == 2u)
        return LK_CALL(LK_PROJ_QUERY)(fs, id, 0) & 0xFFu;
    u32 fn = *(const volatile u32 *)(*(const volatile u32 *)fs + (lk_kind == 0u ? 8u : 132u));
    return LK_CALL(fn)(fs, id, 0) & 0xFFu;
}

/* the UI task's half: stock's SET for each item, then the reply (its own buffers) */
static void lock_run(void)
{
    u32 r = 4u, off = 0u;
    lk_rp[0] = lk_seq[0];
    lk_rp[1] = lk_seq[1];
    lk_rp[2] = 11u | 0x80u;
    lk_rp[3] = 0;
    if (!drive_ok() || RX_HELD()) {
        lk_rp[3] = 4u;
    } else {
        u32 fs = LK_FS();
        s7_put32(lk_rp + r, lk_count);
        r += 4u;
        for (u32 i = 0; i < lk_count; i++) {
            u32 id = lk_ids[i];
            u32 ok = LK_CALL(lk_set[lk_kind])(fs, id, lk_on) & 0xFFu;
            u32 bit = *(const volatile u8 *)(fs + lk_base[lk_kind] + id / 8u) >> (id & 7u) & 1u;
            lk_rp[r++] = (u8)(bit | lock_query(fs, id) << 1 | (ok ? 0u : 0x80u));
            if (bit != lk_on)
                off = 1u;
        }
        lk_rp[3] = !*(const volatile u8 *)(fs + LK_VALID) ? 3u : off ? 5u : 0u;
    }
    for (int k = 0; k < 6; k++)
        lk_tx[k] = sx[k];
    u32 m = 6 + pack7(lk_rp, r, lk_tx + 6);
    lk_tx[m++] = 0xF7;
    lk_state = 0;
    MT_SEND(lk_tx, m);
}

/* --- ERASE (12) and ERASE STATUS (13), protocol 6 (docs/design/multitone/erase-split2.md 2.1-2.6) ------------------
 * Any receiver only SCHEDULES: ERASE writes the request record MTER (sector 0x4D80F0, one write) after 2.6.1's rules;
 * CANCEL (op 0) zeroes it when one is pending. ERASE STATUS reads the request, the checkpoints (0x4D80F1, F2) and the
 * result (0x4D80F3) at each request, never cached. Reply data: ERASE a u32 reason (0, OP 1, TARGET 2, OPEN 3,
 * PENDING 4, IN_USE 5); ERASE STATUS 96 B at 2.6.4's offsets. */
#define ER_REQ   (MT1_DRV_BASE + 0xF0u)
#define ER_CKA   (MT1_DRV_BASE + 0xF1u)
#define ER_RES   (MT1_DRV_BASE + 0xF3u)
#define ER_MTER  0x4D544552u
#define ER_MTEC  0x4D544543u
#define ER_MTEZ  0x4D54455Au                     /* MTEZ (erase-split2.md 2.6.3 printed 0x4D45545A, "METZ": a typo) */
enum { ER_OK = 0, ER_OP = 1, ER_TARGET = 2, ER_OPEN = 3, ER_PENDING = 4, ER_IN_USE = 5 };
static const u32 er_word[5] = {0x53544F50u, 0x534D504Cu, 0x44415441u, 0x534C4F54u, 0x45565259u};  /* STOP SMPL DATA SLOT EVRY */

/* SECTOR read into sec: its record valid (MAGIC, layout 1, SIZE, the CRC-32 of the bytes before the last word)? */
static int er_rec(u32 sector, u32 magic, u32 size)
{
    if (MT_READ(sector, 512u, sec))
        return -1;
    return s7_get32(sec) == magic && sec[4] == 0 && sec[5] == 1u && sec[6] == 0 && sec[7] == size
        && s7_get32(sec + size - 4u) == crc(sec, size - 4u);
}

/* the pending request's op (0 none or not readable) */
static u32 er_pending_op(void)
{
    return er_rec(ER_REQ, ER_MTER, 32u) == 1 ? s7_get32(sec + 8) : 0u;
}

/* -> the status; *WHY the reason */
static u32 cmd_erase(u32 n, u32 *why)
{
    u32 op = n >= 19u ? s7_get32(rq + 3) : 0xFFFFFFFFu, t = n >= 19u ? s7_get32(rq + 7) : 0u;
    u32 id = n >= 19u ? s7_get32(rq + 11) : 0u, word = n >= 19u ? s7_get32(rq + 15) : 0u;
    int got;
    *why = ER_OP;
    if (op > 4u || word != er_word[op])
        return 1u;
    if (op == 0u) {                                            /* CANCEL: idempotent, allowed while an install is open */
        if (t || id)
            return 1u;
        *why = ER_OK;
        if ((got = er_rec(ER_REQ, ER_MTER, 32u)) < 0)
            return 3u;
        if (!got)
            return 0u;
        zero_sec();
        return MT_WRITE(ER_REQ, 512u, sec) ? 3u : 0u;
    }
    if (op == 2u && t <= 1u) {
        *why = ER_TARGET;
        return 1u;
    }
    if ((op == 2u && t > 0x3FFFu) || (op == 3u && (t < 1u || t > 62u)) || ((op == 1u || op == 4u) && t))
        return 1u;
    *why = ER_OPEN;
    if (rx_on)
        return 1u;
    *why = ER_PENDING;
    if ((got = er_rec(ER_REQ, ER_MTER, 32u)) < 0)
        return 3u;
    if (got)
        return 1u;
    *why = ER_IN_USE;
    if (op == 3u && slot_valid(t))
        return 1u;
    *why = ER_OK;
    if ((got = er_rec(ER_RES, ER_MTEZ, 68u)) < 0)
        return 3u;
    u32 serial = got ? s7_get32(sec + 20) + 1u : 1u;
    zero_sec();
    s7_put32(sec, ER_MTER);
    sec[5] = 1u;
    sec[7] = 32u;
    s7_put32(sec + 8, op);
    s7_put32(sec + 12, t);
    s7_put32(sec + 16, id);
    s7_put32(sec + 20, word);
    s7_put32(sec + 24, serial);
    s7_put32(sec + 28, crc(sec, 28u));
    return MT_WRITE(ER_REQ, 512u, sec) ? 3u : 0u;
}

static void er_copy(u8 *d, u32 from, u32 n)
{
    for (u32 i = 0; i < n; i++)
        d[i] = sec[from + i];
}

/* ERASE STATUS's 96 B into D -> the status */
static u32 cmd_erase_status(u8 *d)
{
    u32 serial = 0, id = 0, best = 0;
    int got;
    for (u32 i = 0; i < 96u; i++)
        d[i] = 0;
    if ((got = er_rec(ER_REQ, ER_MTER, 32u)) < 0)
        return 3u;
    if (got) {
        d[0] = 1u;
        d[1] = sec[11];
        er_copy(d + 4, 12, 4);                                 /* target */
        er_copy(d + 8, 16, 4);                                 /* plan id */
        er_copy(d + 12, 24, 4);                                /* serial */
        er_copy(d + 16, 20, 4);                                /* confirm */
        serial = s7_get32(sec + 24);
        id = s7_get32(sec + 16);
        for (u32 k = 0; k < 2u; k++) {                         /* checkpoints A, B: the valid one, the request's, newest */
            if ((got = er_rec(ER_CKA + k, ER_MTEC, 40u)) < 0)
                return 3u;
            if (!got || s7_get32(sec + 8) != serial || s7_get32(sec + 12) != id || s7_get32(sec + 16) <= best)
                continue;
            best = s7_get32(sec + 16);
            d[20] = 1u;
            d[21] = sec[20];
            d[22] = sec[21];
            er_copy(d + 24, 8, 4);
            er_copy(d + 28, 28, 4);
            er_copy(d + 32, 32, 4);
            er_copy(d + 36, 16, 4);
        }
    }
    if ((got = er_rec(ER_RES, ER_MTEZ, 68u)) < 0)
        return 3u;
    if (got) {
        d[40] = 1u;
        d[41] = sec[8];
        d[42] = sec[9];
        d[43] = sec[10];
        er_copy(d + 44, 12, 52);                               /* target .. the slots: 2.6.3's 12..63 at 44..95 */
    }
    return 0u;
}

#ifndef MT_RX_STAGE1
/* 2026-12-01 the install pause (csrc/sampler/pause.c, docs/design/multitone/install-pause.md): every install holds Wishes'
 * transfer pause from BEGIN through the end of END, whatever the host sends. The receiver tells the pause the install's
 * messages (ip_msg: BEGIN, WRITE, END) and its phases (ip_set: 1 a BEGIN taken, 2 END reading back, 3 installed, 4
 * failed or closed); the pause decides, every UI pass, how long they hold it (nothing latched). Stage 1: none of it */
#ifdef MT_RX_NO_PAUSE                            /* RIFT: no install pause (its box is Wishes' pause.c) */
static volatile u32 ip_phase __attribute__((section(".data"))) = 0;
static void ip_msg(void) {}
static void ip_set(u32 phase, u32 slot) { ip_phase = phase; (void)slot; }
#else
extern volatile u32 ip_phase;
extern void ip_msg(void);
extern void ip_set(u32 phase, u32 slot);
#endif
#define IP_MSG(c)          do { if ((c) == 2u || (c) == 3u || (c) == 4u || (c) == 8u) ip_msg(); } while (0)
#define IP_BEGIN(st)       ip_set((st) ? 0u : 1u, (st) ? 0u : rx_slot)
#define IP_END_START()     (rx_on ? (ip_set(2u, 0u), 1) : 0)
#define IP_END_DONE(e, st) do { if (e) ip_set((st) ? 4u : 3u, 0u); } while (0)
#define IP_CLOSED()        do { if (ip_phase == 1u && !rx_on) ip_set(4u, 0u); } while (0)

/* (pause.c, the UI task) -> 1 while an install is open; *NEXT the next offset, *LEN its length */
u32 mt_rx_progress(u32 *next, u32 *len)
{
    *next = rx_next;
    *len = rx_len;
    return rx_on;
}
#else
#define IP_MSG(c)          ((void)0)
#define IP_BEGIN(st)       ((void)0)
#define IP_END_START()     0
#define IP_END_DONE(e, st) ((void)(e))
#define IP_CLOSED()        ((void)0)
#endif

/* -> 1 when MSG was ours (answered), 0 when it is someone else's */
#ifndef MT_RX_STAGE1
/* SIDECAR's +Drive: reads only (the receiver's own sector buffer, the MIDI task) */
static int sp_rd(u32 sector, u8 *b) { return MT_READ(sector, 512u, b); }
static int sp_wr(u32 sector, const u8 *b) { (void)sector; (void)b; return -1; }
#endif

int mt_rx(const u8 *msg, u32 len, u32 source)
{
    if (source != 2u || len < 10u || len > 7u + (RQ_MAX * 8u) / 7u || msg[len - 1] != 0xF7)
        return 0;
    for (int k = 0; k < 6; k++)
        if (msg[k] != sx[k])
            return 0;
    u32 n = unpack7(msg + 6, len - 7, rq, RQ_MAX);
    if (n < 3)
        return 1;
    u8 cmd = rq[2];
    u32 r = 4, a = n >= 7 ? s7_get32(rq + 3) : 0xFFFFFFFFu;
    rp[0] = rq[0];
    rp[1] = rq[1];
    rp[2] = cmd | 0x80;
    rp[3] = 0;
    rx_busy = 1;                                               /* (before the held test: mt_forget's pair) */
    IP_MSG(cmd);                                               /* (the install pause: one of the install's messages) */
    if (!drive_ok() || RX_HELD()) {
        rx_on = 0;
        rp[3] = 4;
    } else if (cmd == 1) {                                     /* INFO */
        struct mt1_root rt;
        if (root_get(&rt))                                     /* a failed read: shown as a fresh root, never stack */
            for (u32 i = 0; i < sizeof rt / 4u; i++)
                ((u32 *)&rt)[i] = 0;
        u32 v[16] = {PROTO, rx_on, rx_slot, rx_next, rt.pick, rt.pending, rt.tries, RX_GUEST(), MT_SLOTS,
                     RX_HL_STATE, RX_HL_CALLS, rt.spare, RX_CAPS, RX_NUMBER, MT_DEV_SECTORS, er_pending_op()};
        for (u32 i = 0; i < 16u; i++, r += 4)
            s7_put32(rp + r, v[i]);
    } else if (cmd == 9) {                                     /* ROUTE */
        struct mt1_root rt;
        /* the route without the reset (the jump) only under a stage 1 that decides early (nobs2 B2): an older one
         * jumped late and wiped the +Drive (2026-11-27). 0, which clears the bit, is always taken */
        if (n < 7) {
            rp[3] = 1;
        } else if ((a & MT1_ROOT_NOBS) && !RX_EARLY()) {
            rp[3] = RX_NOT_EARLY;
        } else if (root_get(&rt)) {
            rp[3] = 3;
        } else {
            rt.spare = (rt.spare & ~MT1_ROOT_NOBS) | (a & MT1_ROOT_NOBS);
            rp[3] = root_put(&rt) ? 3u : 0u;
        }
    } else if (cmd == 10) {                                    /* RESTART */
        if (rx_on || !RX_REMOTE()) {
            rp[3] = 1;
        } else {
            rx_restart_at = RX_DTCN0;
            rx_restart = 1;
        }
    } else if (cmd == 2 || cmd == 8) {                         /* BEGIN, BEGIN2: the status, the reason */
        rp[3] = (u8)cmd_begin(n, cmd == 8);
        IP_BEGIN(rp[3]);
        s7_put32(rp + r, rx_why);
        r += 4;
    } else if (cmd == 3) {
        s7_put32(rp + r, do_write(rq, n, &rp[3]));
        r += 4;
    } else if (cmd == 4) {
        u32 c;
        int ip_end = IP_END_START();                           /* (an open install: CHECKING while it reads back) */
        rp[3] = (u8)cmd_end(&c);
        IP_END_DONE(ip_end, rp[3]);
        s7_put32(rp + r, c);
        s7_put32(rp + r + 4, rx_why);
        r += 8;
    } else if (cmd == 5 || cmd == 6) {
        rp[3] = (u8)cmd_pick(a, cmd == 6);
    } else if (cmd == 7 || cmd == 15) {                        /* SLOT: part 0 the header, 1 the MTID record; LOG */
        u32 part = cmd == 15 ? a : n >= 11u ? s7_get32(rq + 7) : 0u;
        if (cmd == 7 ? a == 0 || a >= MT_SLOTS || part > 1u : part > 3u)
            rp[3] = 1;
        else if (MT_READ(cmd == 15 ? HL_SECTOR : MT1_SLOT_SECTOR(a), 512u, sec))
            rp[3] = 1;
        else
            for (u32 i = 0; i < SLOT_HDR; i++)
                rp[r++] = sec[SLOT_HDR * part + i];
    } else if (cmd == 11) {                                    /* LOCK: kept for the UI task, which answers */
        rp[3] = (u8)lock_take(n);
        if (!rp[3]) {
            rx_busy = 0;
            return 1;
        }
    } else if (cmd == 12) {                                    /* ERASE: the request scheduled (or cancelled) */
        u32 why;
        rp[3] = (u8)cmd_erase(n, &why);
        s7_put32(rp + r, why);
        r += 4;
    } else if (cmd == 14) {                                    /* NOTE */
        rp[3] = (u8)cmd_note(n);
    } else if (cmd == 13) {                                    /* ERASE STATUS */
        rp[3] = (u8)cmd_erase_status(rp + r);
        r += 96u;
#ifndef MT_RX_STAGE1
    } else if (cmd == MT_SP_CMD) {                             /* SIDECAR (2026-12-10; stage 1: its debug chunk) */
        static const struct mt_io sp_io = {sp_rd, sp_wr};
        rp[3] = 1;                                             /* (the services set it; none: "not offered") */
        r += mt_sp_cmd(&sp_io, rq + 3, n - 3u, rp + r, sec, &rp[3]);
#endif
    } else {
        rp[3] = 2;
    }
    for (int k = 0; k < 6; k++)
        tx[k] = sx[k];
    IP_CLOSED();                                               /* (an install closed by a failed WRITE or a hold) */
    u32 m = 6 + pack7(rp, r, tx + 6);
    tx[m++] = 0xF7;
    rx_busy = 0;
    MT_SEND(tx, m);
    return 1;
}

/* RESTART's second half, from the UI loop every pass (Wishes: page.c; stage 1: mt1_poll): 200 ms after the request,
 * unless something now holds the receiver (an erase, a FORGET, an install opened since), our soft reset as stage 1's
 * reset_with: the panel link quiet (guest.h: returns with interrupts masked), the kernel's mark and the bootstrap's
 * reboot marker word cleared, RCR SOFTRST. The same reset stage 1 makes before every chain, so the DN2 boots as at
 * power-on (the card keeps its power). */
void mt_rx_poll(void)
{
    if (lk_state)
        lock_run();                                            /* LOCK (11): stock's setters, in the UI task */
    if (!rx_restart || RX_DTCN0 - rx_restart_at < RX_RESTART_WAIT)
        return;
    if (rx_busy || rx_on || RX_HELD()) {
        rx_restart = 0;                                        /* dropped: the host sees no restart and asks again */
        return;
    }
    mt1_panel_quiet();
    __asm__ volatile("move.w #0x2700,%%sr" ::: "memory");
    *(volatile u32 *)(MT_MARK + MT1_UC) = 0;              /* the mark's magic (uncached alias), never a stale chain */
    *(volatile u32 *)MT_MARK = 0;
    *(volatile u32 *)0x48000000u = 0;
    *(volatile u8 *)0xEC090000u = 0x80;
    for (;;)
        ;
}

/* FORGET for REMOVE FIRMWARE (csrc/sampler/eraseall.c, the UI task): 7D 03 command 6's own code. The receiver (the
 * MIDI task) shares the sector buffer: each side sets its flag, then looks at the other's (rx_busy set before the
 * held test, rx_forgetting before this test), so they never run together; a receive at work refuses it (3, tried
 * again by the User). -> 0 done, else cmd_pick's status */
u32 mt_forget(u32 slot)
{
    rx_forgetting = 1;
    if (rx_busy) {
        rx_forgetting = 0;
        return 3u;
    }
    u32 st = cmd_pick(slot, 2);
    rx_forgetting = 0;
    return st;
}

/* the slot this firmware was booted from by the kernel (REMOVE FIRMWARE never takes it), 0 none (stage 1: stock) */
u32 mt_booted_slot(void)
{
#ifdef MT_RX_STAGE1
    return 0;
#else
    const volatile struct mt_head *hd = (const volatile struct mt_head *)MT_LOAD;
    return booted_as_guest() ? hd->state->slot : 0u;
#endif
}

#if !defined(MT_RX_STAGE1) && !defined(MT_RX_NO_HEALTHY)   /* (RIFT: its own, csrc/sampler/mtguest.c) */
void mt_healthy(void)
{
    struct mt1_root r;
    hl_calls++;
    if (!booted_as_guest()) {
        hl_state = 1;
        return;
    }
    if (!drive_ok() || smp_er_lock) {
        hl_state = 2;
        return;
    }
    if (root_get(&r)) {
        hl_state = 3;
        return;
    }
    if (!r.pending) {
        hl_state = 4;
        return;
    }
    r.pending = 0;
    r.tries = 0;
    hl_state = root_put(&r) ? 6u : 5u;
}
#endif
