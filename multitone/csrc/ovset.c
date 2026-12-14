/* Overtone as a Multitone member: REMOTE CONTROL in SETTINGS > SYSTEM > USB CONFIG and its sector OVSS (w0ts; the
 * pattern of w0ts' DigiRust port, multitone/csrc/drset.c, itself dn2-wishes csrc/devtest/usbcfg.c, REMOTE CONTROL
 * alone).
 *
 * The setting: Multitone's receiver (vendor guestrx.c, RX_REMOTE) answers RESTART only while it is ON, and the test
 * channel (vendor devtest.c) answers only its plain reads while it is OFF, as in Wishes, RIFT and DigiRust. Default ON
 * (no OVSS yet); a FACTORY RESET from the start-up menu turns it OFF. It is kept in OVSS, this member's own settings
 * sector (the Multitone registry: line 5's +Drive range END-0x17FF..END-0x1000, its first sector END-0x17FF), END the
 * device's last sector, so OVSS = the device's sectors - 0x1800. Read once when the +Drive is up, written from the UI
 * loop after a change. A device too small for a top range above the library (0x700000 + 1 GiB) has no OVSS: the
 * setting then lives in RAM only.
 *   OVSS: u32 'OVSS', u32 version 1, u32 flags (bit 0: REMOTE CONTROL OFF), u32 check (~w0 ^ w1 ^ w2), zeros.
 *
 * Stock's view (measured in the OS 1.12 image; Overtone 1.15 leaves the view, the routines below and the site as
 * stock's): UsbConfigMenuView::rebuild (0x40104F42) adds its three choices, each a MenuItem (0x54 bytes, built by
 * 0x401173B8 from four std::function and -1, 8) handed to the view's vtable slot 8, then puts the cursor back (vtable
 * slot 0x1C, at 0x40105220). The jmp there (ovusb.S ovs_rebuild) adds this row first. The four functions, in the
 * constructor's order:
 *   label  std::string(MenuItem&)                 ovusb.S ovs_label: "REMOTE CONTROL"
 *   yes    void(MenuItem&)                         ovs_yes: toggles
 *   draw   void(MenuItem&, Bitmap&, int x, int y)  ovs_draw: stock's box, filled while ON
 *   turn   void(MenuItem&, int)                    ovs_turn: > 0 ON, < 0 OFF
 * Each std::function is {functor storage (8), manager, invoker}: a functor kept as a heap pointer to the view,
 * managed by stock's own managers (0x401048A8: clone and free; the label's, empty, by 0x40104856), so the item copies
 * and frees them as it does stock's. While Outbox 8 handles USB, stock's rebuild adds nothing, and neither does
 * this. */

typedef unsigned int u32;
typedef unsigned char u8;
#define D_ __attribute__((section(".data")))

#define DRV_READ    ((int (*)(u32, u32, void *))0x4012C87Au)       /* (sector, bytes, buf) -> 0 ok; its own lock */
#define DRV_WRITE   ((int (*)(u32, u32, const void *))0x4012CA60u)
#define DRV_READY   (*(volatile u32 *)0x4461C68Cu)                  /* the +Drive is up */
#define DRV_SECTORS (*(volatile u32 *)0x4461C6B0u)                  /* its size, sectors */
#define BOOT_FLAGS  (*(volatile u32 *)0x40287A60u)                  /* the boot flags */
#define BOOT_FACTORY_RESET 2u

#define OVSS_MAGIC     0x4F565353u               /* 'OVSS' */
#define OVSS_VERSION   1u
#define OVSS_FROM_END  0x1800u                   /* OVSS = the device's sectors - 0x1800 = END - 0x17FF */
#define OVSS_REMOTE_OFF 1u
#define OVSS_FLOOR     (0x700000u + 0x200000u)   /* the library's start + its ceiling (the registry's top 1 GiB) */

/* operator new returns its pointer in d0; the compiler reads a returned pointer from a0: declared u32, cast */
#define OP_NEW    ((u32 (*)(u32))0x40120544u)
#define FN_FREE   ((void (*)(void *))0x40188366u)                  /* std::function's destructor */
#define MENU_ITEM ((void (*)(void *, void *, void *, void *, void *, int, int))0x401173B8u)
#define MGR_EMPTY ((void *)0x40104856u)                            /* the label lambda's manager (1-byte functor) */
#define MGR_VIEW  ((void *)0x401048A8u)                            /* a choice's lambda's manager (the view) */
#define BLIT      ((void (*)(void *, const void *, int, int, int))0x40115ADCu)
#define BOX_ICONS (*(u8 *volatile *)0x44645D84u)                  /* the box: +0 empty, +28 filled */
#define BOX_STRIDE 28
#define REBUILD   ((void (*)(void *))0x40104F42u)                  /* UsbConfigMenuView::rebuild */
#define ITEM_BYTES 0x54u

u8 set_remote D_ = 1;                            /* REMOTE CONTROL: 1 ON, 0 OFF (guestrx.c RX_REMOTE, devtest.c) */
static u8 set_dirty D_ = 0, set_loaded D_ = 0, set_reset_seen D_ = 0;
u32 ovs_reads D_ = 0, ovs_writes D_ = 0;         /* OVSS sectors read / written (the emulator's checks) */
u32 ovs_items D_ = 0, ovs_changes D_ = 0;        /* rows added, changes from the menu */
static u32 ovs_sec[128] __attribute__((aligned(16)));   /* BSS, never the image (stock's DMA fills it) */

static u32 ovss_sector(void)
{
    return DRV_READY && DRV_SECTORS > OVSS_FLOOR ? DRV_SECTORS - OVSS_FROM_END : 0u;
}

static u32 ovss_check(const u32 *s)
{
    return ~s[0] ^ s[1] ^ s[2];
}

static void ovss_read(void)
{
    u8 touched = set_dirty, r0 = set_remote;
    u32 s = ovss_sector();
    set_loaded = 1;
    if (DRV_READ(s, 512u, ovs_sec) == 0) {
        ovs_reads++;
        if (ovs_sec[0] == OVSS_MAGIC && ovs_sec[1] == OVSS_VERSION && ovs_sec[3] == ovss_check(ovs_sec))
            set_remote = (ovs_sec[2] & OVSS_REMOTE_OFF) == 0;
    }
    if (touched)                                 /* changed before the +Drive was up: the player's value wins */
        set_remote = r0;
}

static void ovss_write(void)
{
    u32 s = ovss_sector();
    set_dirty = 0;
    for (int k = 0; k < 128; k++)
        ovs_sec[k] = 0;
    ovs_sec[0] = OVSS_MAGIC;
    ovs_sec[1] = OVSS_VERSION;
    ovs_sec[2] = set_remote ? 0u : OVSS_REMOTE_OFF;
    ovs_sec[3] = ovss_check(ovs_sec);
    if (DRV_WRITE(s, 512u, ovs_sec) == 0)
        ovs_writes++;
}

/* from the UI loop (ovmt.c ovm_poll), every pass */
void ovs_poll(void)
{
    if ((BOOT_FLAGS & BOOT_FACTORY_RESET) && !set_reset_seen) {
        set_reset_seen = 1;
        set_remote = 0;
        set_dirty = 1;
    }
    if (!ovss_sector())
        return;
    if (!set_loaded)
        ovss_read();
    if (set_dirty)
        ovss_write();
}

/* -- the USB CONFIG row ---------------------------------------------------------------------------------------- */

struct fn { void *store, *pad, *manager, *invoker; };           /* std::function, 16 bytes */
extern void ovs_label(void);                                    /* ovusb.S: the label (a std::string by %a0) */

static void *view_of(void **store)                              /* the functor: a heap pointer to the view */
{
    return **(void ***)store;
}

/* a change: written by ovs_poll from the UI loop, and the view rebuilt as stock's choices do after theirs
 * (0x40105256), which draws it again with the cursor where it was. Rebuild frees the items, this one too: nothing of
 * the item or its functor is touched after it */
static void set(void *view, int on)
{
    if ((u8)on == set_remote)
        return;
    set_remote = (u8)on;
    set_dirty = 1;
    ovs_changes++;
    REBUILD(view);
}

void ovs_yes(void **store, void *item)
{
    (void)item;
    set(view_of(store), !set_remote);
}

void ovs_turn(void **store, void *item, int delta)
{
    (void)item;
    if (delta)
        set(view_of(store), delta > 0);
}

void ovs_draw(void **store, void *item, void *bitmap, int x, int y)
{
    (void)store;
    (void)item;
    BLIT(bitmap, BOX_ICONS + (set_remote ? BOX_STRIDE : 0), x + 11, y, 0);
}

static void make(struct fn *f, void *view, void *manager, void *invoker)
{
    f->pad = 0;
    f->manager = manager;
    f->invoker = invoker;
    if (view) {
        void **p = (void **)OP_NEW(4);
        *p = view;
        f->store = p;
    } else {
        f->store = (void *)OP_NEW(1);
    }
}

/* ovusb.S ovs_rebuild, from UsbConfigMenuView::rebuild after its three choices */
void ovs_item(void *view)
{
    struct fn f[4];
    make(&f[0], 0, MGR_EMPTY, (void *)ovs_label);
    make(&f[1], view, MGR_VIEW, (void *)ovs_yes);
    make(&f[2], view, MGR_VIEW, (void *)ovs_draw);
    make(&f[3], view, MGR_VIEW, (void *)ovs_turn);
    void *item = (void *)OP_NEW(ITEM_BYTES);
    MENU_ITEM(item, &f[0], &f[1], &f[2], &f[3], -1, 8);
    void (*add)(void *, void *) = (*(void (***)(void *, void *))view)[2];   /* vtable slot 8 */
    add(view, item);
    for (int k = 3; k >= 0; k--)
        FN_FREE(&f[k]);
    ovs_items++;
}
