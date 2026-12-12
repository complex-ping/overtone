/* Multitone (stock OS 1.12 port, 2026-12-10): RIFT as a guest with a kernel reports healthy.
 *
 * Multitone stage 1 (in the flash) chains the firmware picked in its root (+Drive sector 0x4D8000, 'MTRO') and marks
 * the pick pending; a pick still pending at the next power-on counts a try, and at two tries stage 1 boots stock
 * instead (the Multitone repository's docs/design.md 1.5, spec/boot-rule.md 4). After 30 s of UI, when the kernel
 * booted this firmware (its head at MT_LOAD, its state "booted"), this clears the root's pending and tries, once:
 * stage 1 keeps booting RIFT. Booted directly (flashed as the OS, or no stage 1), it does nothing.
 *
 * The same report as dn2-wishes' (csrc/multitone/guestrx.c mt_healthy, csrc/safemode/normal.c sm_poll): the root's
 * and the kernel head's layouts are Multitone's (dn2-wishes csrc/multitone/s1.h, mt.h), copied here. Only the root
 * sector is ever written, and only when it checks and is pending; never while ERASE MOD DATA runs. */

typedef unsigned int u32;
typedef unsigned char u8;
#define D_ __attribute__((section(".data")))

#define BLK_READ  ((int (*)(u32, u32, void *))0x4012C87Au)          /* (sector, bytes, buf) -> 0 ok (jump.c) */
#define BLK_WRITE ((int (*)(u32, u32, const void *))0x4012CA60u)
#define BLK_READY (*(volatile u32 *)0x4461C68Cu)
#define BLK_SECTORS (*(volatile u32 *)0x4461C6B0u)
#define PANEL_TICK (*(volatile u32 *)0x466768B0u)                   /* the panel module's tick, 0..4095, wraps */
#define HEALTHY_TICKS 3630u                                         /* 30 s of UI (SAFE MODE's SM_HEALTHY) */

#define MT_LOAD 0x47F00000u                                         /* the kernel (mt.h) */
#define MT_MARK 0x47F0FF00u
#define MT_MAGIC_HEAD 0x4D544B54u                                   /* 'MTKT' */
#define MT_WHY_BOOTED 1u
#define MT_ROOT_SECTOR 0x4D8000u                                    /* s1.h MT1_DRV_BASE */
#define MT_DRV_END 0x5D8000u
#define MT_MAGIC_ROOT 0x4D54524Fu                                   /* 'MTRO' */
#define MT_VERSION 1u

struct mt_state_head { volatile u32 why, base, slot; };            /* mt.h struct mt_state's first words */
struct mt_head { u32 magic, build; const struct mt_state_head *state; u32 spare; };
struct mt_root { u32 magic, version, pick, pending, tries, last_why, spare, crc; };
_Static_assert(sizeof(struct mt_root) == 32u, "s1.h struct mt1_root: 8 words");

extern int smp_er_lock;                                             /* ERASE MOD DATA (erase.c): nothing written */

/* what the report did: 0 not yet, 1 not booted as a guest, 2 no +Drive or an erase, 3 a read failed, 4 the root not
 * valid or not pending, 5 written, 6 the write failed (for the emulator's check) */
u32 mtg_state D_ = 0;
u32 mtg_calls D_ = 0;
static u32 mtg_mono D_ = 0, mtg_last D_ = 0, mtg_polls D_ = 0, mtg_done D_ = 0;
/* the report's +Drive sector: stock's driver fills it by DMA, so it never lies in a placed image (dn2-wishes' RAM guard).
 * RIFT gives a fixed address (cpage.py MTG_SEC: its renderer has no BSS); elsewhere it is BSS, which the platform
 * loader zeroes. Nothing needs it zeroed: the report reads the root into it before it looks at it. */
#ifdef MTG_SEC
#define mtg_sec ((u8 *)MTG_SEC)
#else
static u8 mtg_sec[512] __attribute__((aligned(16)));
#endif

static u32 crc32(const u8 *b, u32 n)
{
    u32 c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static int booted_as_guest(void)
{
    const volatile struct mt_head *hd = (const volatile struct mt_head *)MT_LOAD;
    u32 st = (u32)hd->state;
    return hd->magic == MT_MAGIC_HEAD && st >= MT_LOAD && st < MT_MARK
        && ((const volatile struct mt_state_head *)st)->why == MT_WHY_BOOTED;
}

void mt_healthy(void)                             /* (the name dn2-wishes' harnesses hook: emu_guest_long.py) */
{
    struct mt_root *r = (struct mt_root *)mtg_sec;
    mtg_calls++;
    if (!booted_as_guest()) {
        mtg_state = 1;
        return;
    }
    if (!BLK_READY || BLK_SECTORS < MT_DRV_END || smp_er_lock) {
        mtg_state = 2;
        return;
    }
    if (BLK_READ(MT_ROOT_SECTOR, 512u, mtg_sec)) {
        mtg_state = 3;
        return;
    }
    if (r->magic != MT_MAGIC_ROOT || r->version != MT_VERSION || r->crc != crc32(mtg_sec, 28u) || !r->pending) {
        mtg_state = 4;                          /* never a root of our own making: stage 1 owns it */
        return;
    }
    r->pending = 0;
    r->tries = 0;
    r->crc = crc32(mtg_sec, 28u);
    mtg_state = BLK_WRITE(MT_ROOT_SECTOR, 512u, mtg_sec) ? 6u : 5u;
}

/* every UI pass (page.c wr_poll): after 30 s of UI, the report, once */
void mt_guest_poll(void)
{
    if (mtg_done)
        return;
    u32 t = PANEL_TICK & 4095u;
    if (mtg_polls++)
        mtg_mono += (t - mtg_last) & 4095u;
    mtg_last = t;
    if (mtg_mono >= HEALTHY_TICKS) {
        mtg_done = 1;
        mt_healthy();
    }
}
