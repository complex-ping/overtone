/* Multitone stage 1: what it does, on the screen (the User, 2026-11-25: "it should put on screen what it does. like
 * 'booting stock firmware.'"). At the decision point (mt1_late) stock's UI is not running: the panel shows stock's boot
 * logo, and stock's panel link is already up (the boot routine opens the panel UART at 0x400ceeb6 and sends its first
 * commands through the same calls). So the message goes out as stock's own UI sends a whole frame (0x40131f54): each
 * of the 128 groups (8 columns of one 8-row page) through stock's group sender 0x40131f04(column, page, 8 bytes; the
 * panel's mutex, `0x10|page`, the column, the bytes), then stock's show (0x40131eec, `0xB8`). The bytes go into
 * stock's 4 KiB UART ring and out by DMA: the calls return at once (1,281 bytes, about 82 ms on the wire at 15,625
 * bytes a second), nothing waits for the panel. Each group is also written into stock's BACK buffer (*0x402a10cc),
 * which stock keeps as "the frame on the glass" (docs/research/coldfire/display-path.md, line-only updates): stock's next draw diffs
 * against it (0x40131fd2) and so sends every group the message changed. Where stock goes on, its next panel draw came
 * about 289 M instructions after the message in the emulator (STOP held: a panel_diff, no whole-frame send first).
 *
 * The frame is composed group by group, no buffer: the panel's layout (emu/panel.py, read off stock's diff) is a byte
 * a column of each 8-row page, page 0 the BOTTOM rows, bit n = row 8 * (7 - page) + n. The glyphs are a plain 5x7
 * font of our own (0x20..0x5F; lower case shown as upper case), a column byte each, bit 0 the top row: stock's fonts
 * are reached through the UI's font registry (0x44508ee0), which the decision point does not use.
 *
 * The progress bar (progress.h, the User 2026-11-25): a chain's frame carries a bar; mt1_bar sends its page alone (14
 * groups) when it grows, and only when stock's ring has room for it (no wait). The same file is linked into Wishes'
 * page chunk (dnfw.waverider.cpage): mt_prog_guest draws there at the guest's decision point and first UI pass, the
 * same way (Wishes is stock 1.12 underneath: the same panel calls).
 *
 * The boot screen (the User, 2026-11-28: "always the progress bar at the top. no stop - two lines: 1- name + 2 version
 * + date", in capitals; the same day, the final word: "MULTITONE" and "0.0.1 YYYY-MM-DD" above the bar, "BOOTING
 * SLOT 1" and "WISHES" below it, all centred; the guest's name and "<version> <YYYY-MM-DD>" above the bar the same
 * way): the rows below (ROW_UP, BAR_Y, ROW_DOWN). Each line is centred on its own: on 128 x 64 a line holds 21 characters, names and versions are short (6..16), and
 * centred lines sit over the centred bar as one block, where left-aligned ones would leave the bar's right half bare.
 * Stage 1 (stage1.c show_s1) draws its three lines; the guest (guestbar.c) its own two, compiled in, with the bar at
 * the same rows from where stage 1 left it (the bootstrap's own boot screen comes between them on the reset route). */

#include "s1.h"
#include "progress.h"
#include "guest.h"

typedef uint32_t u32;
typedef uint8_t u8;

#define P_GROUP     ((void (*)(u32, u32, const u8 *))0x40131F04u)   /* stock: one group (column, page, 8 bytes) */
#define P_SHOW      ((void (*)(void))0x40131EECu)                    /* stock: the panel's show (0xB8) */
#ifdef MT1_EARLY
/* stage 1's build (nobs2 B2): the panel through s1early.c's io, which is stock's sender late and our polled UART8
 * transmitter (early/e_panel.c) while the early decision runs; Wishes' page chunk and SAFE MODE build without it */
#include "early/early.h"
#undef P_GROUP
#undef P_SHOW
#define P_GROUP     mt1_p_group
#define P_SHOW      mt1_p_show
#endif
#define P_BACK      (*(volatile u32 *)0x402A10CCu)                    /* stock's BACK: -> the frame on the glass */
#define P_BUSY      (*(volatile const u32 *)0x4058E5BCu)              /* stock's UART ring: a DMA under way */
#define P_QUEUED    (*(volatile const u32 *)0x4058E5D8u)              /* bytes queued behind it */
#define DTCN0       (*(volatile const u32 *)0xFC07000Cu)              /* DMA timer 0, 132 MHz, free running */
#define W           128u
#define ADV         6u                                               /* a glyph and its gap */
#define LINE_H      10u
#define QUIET_TICKS (132000000u / 1000u * 150u)                      /* 150 ms */
#define QUIET_SPINS 2000000u                                         /* polls (the emulator's clock may not move) */
#define P_COUNT1K   (*(volatile const int32_t *)0x4058E5E8u)           /* stock's 1 KiB ring: bytes left (0x400023fe) */
#define USR8        (*(volatile const u8 *)0xEC070004u)                /* UART8's USR: bit 3 TxEMP */
#define USR_TXEMP   0x08u

/* The texts and the font are data, kept in .data (outside the code and constants the gate's ColdFire check reads as
 * instructions: a text in .rodata, "STOCK 1.12 (STOP)", decoded there as `movel %a1@(31,%d2:l:8),%d0`, a scale-8 mode). */
char mt1_txt_failed[] __attribute__((section(".data"))) = "FAILED TWICE";
char mt1_txt_stock[] __attribute__((section(".data"))) = "1.12 + MULTITONE";   /* stage 1 itself: Elektron OS 1.12 with the Multitone kernel (the User, 2026-11-26: not "stock 1.12") */
static char txt_slot[] __attribute__((section(".data"))) = "SLOT ";
static char txt_booting[] __attribute__((section(".data"))) = "BOOTING ";

u8 mt1_font[64][5] __attribute__((section(".data"), aligned(4))) = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, {0x00, 0x00, 0x5F, 0x00, 0x00}, {0x00, 0x07, 0x00, 0x07, 0x00},
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, {0x24, 0x2A, 0x7F, 0x2A, 0x12}, {0x23, 0x13, 0x08, 0x64, 0x62},
    {0x36, 0x49, 0x55, 0x22, 0x50}, {0x00, 0x05, 0x03, 0x00, 0x00}, {0x00, 0x1C, 0x22, 0x41, 0x00},
    {0x00, 0x41, 0x22, 0x1C, 0x00}, {0x08, 0x2A, 0x1C, 0x2A, 0x08}, {0x08, 0x08, 0x3E, 0x08, 0x08},
    {0x00, 0x50, 0x30, 0x00, 0x00}, {0x08, 0x08, 0x08, 0x08, 0x08}, {0x00, 0x60, 0x60, 0x00, 0x00},
    {0x20, 0x10, 0x08, 0x04, 0x02}, {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31}, {0x18, 0x14, 0x12, 0x7F, 0x10},
    {0x27, 0x45, 0x45, 0x45, 0x39}, {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
    {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E}, {0x00, 0x36, 0x36, 0x00, 0x00},
    {0x00, 0x56, 0x36, 0x00, 0x00}, {0x00, 0x08, 0x14, 0x22, 0x41}, {0x14, 0x14, 0x14, 0x14, 0x14},
    {0x41, 0x22, 0x14, 0x08, 0x00}, {0x02, 0x01, 0x51, 0x09, 0x06}, {0x32, 0x49, 0x79, 0x41, 0x3E},
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, {0x7F, 0x49, 0x49, 0x49, 0x36}, {0x3E, 0x41, 0x41, 0x41, 0x22},
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 0x09, 0x09, 0x01, 0x01},
    {0x3E, 0x41, 0x41, 0x51, 0x32}, {0x7F, 0x08, 0x08, 0x08, 0x7F}, {0x00, 0x41, 0x7F, 0x41, 0x00},
    {0x20, 0x40, 0x41, 0x3F, 0x01}, {0x7F, 0x08, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40},
    {0x7F, 0x02, 0x04, 0x02, 0x7F}, {0x7F, 0x04, 0x08, 0x10, 0x7F}, {0x3E, 0x41, 0x41, 0x41, 0x3E},
    {0x7F, 0x09, 0x09, 0x09, 0x06}, {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 0x09, 0x19, 0x29, 0x46},
    {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7F, 0x01, 0x01}, {0x3F, 0x40, 0x40, 0x40, 0x3F},
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, {0x7F, 0x20, 0x18, 0x20, 0x7F}, {0x63, 0x14, 0x08, 0x14, 0x63},
    {0x03, 0x04, 0x78, 0x04, 0x03}, {0x61, 0x51, 0x49, 0x45, 0x43}, {0x00, 0x00, 0x7F, 0x41, 0x41},
    {0x02, 0x04, 0x08, 0x10, 0x20}, {0x41, 0x41, 0x7F, 0x00, 0x00}, {0x04, 0x02, 0x01, 0x02, 0x04},
    {0x40, 0x40, 0x40, 0x40, 0x40},
};

struct mt1_msg mt1_msg __attribute__((section(".data"), aligned(4))) = {0};

/* the boot frame (progress.h; the User, 2026-11-28): two lines above the bar, the bar, two lines under it, every
 * line centred:
 *   rows  7..13  line 1 ("MULTITONE"; the guest: its name)
 *   rows 17..23  line 2 ("0.0.1 YYYY-MM-DD"; the guest: "<version> <YYYY-MM-DD>")
 *   rows 28..35  the bar: a 1-pixel frame on rows 28 and 35 from x BAR_X0 to BAR_X1, 100 columns inside (one a
 *                percent), filled on rows 30..33
 *   rows 40..46  line 3 ("BOOTING SLOT 1"; the guest: none)
 *   rows 50..56  line 4 (the slot's name, "WISHES"; the guest: none)
 * Lines 10 rows apart (the 5x7 font and 3 blank rows), the bar 4 rows from the lines on each side: the block (50 rows)
 * centred on the 64, 7 blank rows over it and under it. The bar spans pages 4 and 3 (rows 24..39, nothing else
 * drawn there), so a bar update is those two pages. Both halves draw the bar and their lines at the same rows: the
 * hand-over moves nothing but the text. */
#define BAR_Y       28u
#define BAR_PAGE0   (7u - BAR_Y / 8u)                                /* the page holding the bar's top row (4) */
#define BAR_PAGE1   (7u - (BAR_Y + 7u) / 8u)                         /* ... and its bottom row (3) */
#define BAR_END     0xFFu                                            /* bit n = row BAR_Y + n: rows 28..35 */
#define BAR_EMPTY   0x81u                                            /* rows 28, 35 */
#define BAR_FULL    0xBDu                                            /* rows 28, 30..33, 35 */
#define ROW_UP      7u                                               /* line 1's top row; line 2 ROW_UP + LINE_H */
#define ROW_DOWN    40u                                              /* line 3's top row; line 4 ROW_DOWN + LINE_H */
#define BAR_X0      13u
#define BAR_X1      114u
#define BAR_BYTES   (2u * 14u * 10u + 1u)                            /* a bar update on the wire: 28 groups, a show */
#define P_CITER     (*(volatile const uint16_t *)0xFC045474u)          /* the ring's eDMA channel: its counts */
#define P_BITER     (*(volatile const uint16_t *)0xFC04547Cu)
#define P_HEAD      (*(volatile const u32 *)0x4058E5D0u)              /* the ring's write and send indices */
#define P_SENT      (*(volatile const u32 *)0x4058E5DCu)
#define NO_BAR      0xFFFFFFFFu

static u32 len(const char *s)
{
    u32 n = 0;
    while (s[n] && n < MT1_MSG_COLS)
        n++;
    return n;
}

/* the glyph column byte of line L at screen column X (0 past its text or in a gap) */
static u32 column(const char *const *lines, u32 l, u32 x)
{
    const char *s = lines[l];
    u32 n = len(s), x0 = (W - (n * ADV - 1u)) / 2u;
    if (!n || x < x0 || x >= x0 + n * ADV)
        return 0;
    u32 i = (x - x0) / ADV, c = (x - x0) % ADV;
    if (c == 5u)
        return 0;
    u32 ch = (u8)s[i];
    if (ch >= 'a' && ch <= 'z')
        ch -= 32u;
    if (ch < 0x20u || ch > 0x5Fu)
        ch = '?';
    return mt1_font[ch - 0x20u][c];
}

static u32 bar_byte(u32 x, u32 pct)
{
    if (x < BAR_X0 || x > BAR_X1)
        return 0;
    if (x == BAR_X0 || x == BAR_X1)
        return BAR_END;
    return x - BAR_X0 - 1u < pct ? BAR_FULL : BAR_EMPTY;
}

static volatile u8 *back(void)
{
#ifdef MT1_EARLY
    return mt1_p_back();
#endif
    u32 b = P_BACK;
    return b >= 0x40000000u && b <= 0x48000000u - 1024u ? (volatile u8 *)b : 0;
}

/* one group (8 columns of PAGE from COL): composed, written into BACK, sent */
static void group(const char *const *lines, u32 n, u32 top, u32 pct, u32 page, u32 col, volatile u8 *fb)
{
    /* TOP: the first line's top row, the next ones LINE_H apart (no bar), or the boot frame's rows (a bar) */
    u32 band = 8u * (7u - page);                        /* the band's top row */
    u8 b[8];
    for (u32 k = 0; k < 8u; k++) {
        u32 v = 0;
        for (u32 l = 0; l < n; l++) {
            u32 y = pct == NO_BAR ? top + l * LINE_H : l < 2u ? ROW_UP + l * LINE_H : ROW_DOWN + (l - 2u) * LINE_H;
            if (y + 7u <= band || y >= band + 8u)
                continue;
            u32 g = column(lines, l, col + k);
            v |= y >= band ? g << (y - band) : g >> (band - y);
        }
        if (pct != NO_BAR && (page == BAR_PAGE0 || page == BAR_PAGE1)) {
            u32 g = bar_byte(col + k, pct);             /* bit n = row BAR_Y + n */
            v |= BAR_Y >= band ? g << (BAR_Y - band) : g >> (band - BAR_Y);
        }
        b[k] = (u8)v;
        if (fb)
            fb[page + 8u * (col + k)] = (u8)v;
    }
    P_GROUP(col, page, b);
}

/* a whole frame: up to MT1_MSG_LINES lines, each centred; with no bar the block is centred on the screen, with one
 * (PCT 0..100) the boot frame's rows (two lines above the bar, two under it) */
static void frame(const char *const *lines, u32 n, u32 pct)
{
    u32 t0 = DTCN0;
    if (n > MT1_MSG_LINES)
        n = MT1_MSG_LINES;
    u32 top = (64u - (n * LINE_H - 3u)) / 2u;
    volatile u8 *fb = back();
    for (u32 page = 0; page < 8u; page++)
        for (u32 col = 0; col < W; col += 8u)
            group(lines, n, top, pct, page, col, fb);
    P_SHOW();
    mt1_msg.shown++;
    mt1_msg.bar = pct;
    mt1_msg.t_cost = DTCN0 - t0;
}

void mt1_show(const char *const *lines, u32 n)
{
    frame(lines, n, NO_BAR);
}

void mt1_show_bar(const char *const *lines, u32 n, u32 pct)
{
    frame(lines, n, pct > 100u ? 100u : pct);
}

/* room for N more bytes in stock's 4 KiB UART ring, by stock's own test (0x4000220c: it waits while 4096 - the
 * bytes in flight < the bytes queued + N), with a margin: a bar update is skipped rather than ever waited for */
static int ring_room(u32 n)
{
#ifdef MT1_EARLY
    if (mt1_io_early)
        return 1;
#endif
    u32 used = ((u32)P_CITER - (u32)P_BITER + P_HEAD - P_SENT) & 0xFFFu;
    return 4096u - used >= P_QUEUED + n + 64u;
}

/* the bar alone, to PCT (only when it grew, and only while stock's UART ring has room: never a wait) */
void mt1_bar(u32 pct)
{
    if (pct > 100u)
        pct = 100u;
    if (mt1_msg.bar == NO_BAR || pct <= mt1_msg.bar || !ring_room(BAR_BYTES))
        return;
    volatile u8 *fb = back();
    u32 c0 = BAR_X0 & ~7u, c1 = BAR_X1;
#ifdef MT1_EARLY
    if (mt1_io_early) {                         /* polled at 15,625 B/s: only the groups whose columns filled */
        c0 = (BAR_X0 + 1u + mt1_msg.bar) & ~7u;
        c1 = BAR_X0 + pct;
    }
#endif
    for (u32 page = BAR_PAGE1; page <= BAR_PAGE0; page++)
        for (u32 col = c0; col <= c1; col += 8u)
            group(0, 0, 0, pct, page, col, fb);
    P_SHOW();
    mt1_msg.bar = pct;
    mt1_msg.bars++;
}

/* --- before our soft reset (guest.h; docs/research/coldfire/guest-hang-2026-11-27.md, cause A) --- */

struct mt1_quiet mt1_quiet __attribute__((section(".data"), aligned(4))) = {0, 0, 0};

/* stock's own test before its reset (0x400023f6): nothing queued (0x4058E5D8), its 1 KiB ring empty (0x4058E5E8),
 * then UART8's transmitter empty (USR TxEMP: the last byte off the wire, not only handed to the UART); and no DMA
 * of the 4 KiB ring under way (busy 0x4058E5BC, cleared by the TX-done interrupt 0x40001e7c) */
static int panel_idle(void)
{
    return !P_BUSY && (int32_t)P_QUEUED <= 0 && P_COUNT1K <= 0 && (USR8 & USR_TXEMP);
}

static u32 sr_mask(void)                     /* -> the SR before; interrupts masked */
{
    u32 sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) : : "memory");
    return sr;
}

static void sr_put(u32 sr)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory");
}

/* the panel link quiet, then interrupts masked (the caller's reset follows). The wait runs with interrupts as the
 * caller had them (on: the TX-done interrupt moves the queued bytes on); the idle test is made again with interrupts
 * masked, so no task or interrupt queues a byte between the test and the reset (else unmasked and waited again). At
 * most 150 ms by DMA timer 0 and QUIET_SPINS polls; on time-out the reset goes ahead (masked). */
void mt1_panel_quiet(void)
{
    u32 t0 = DTCN0, polls = 0, end = MT1_QUIET_TIMEOUT;
    mt1_quiet.calls++;
#ifdef MT1_EARLY
    if (mt1_io_early) {                         /* early: no ring of stock's, our own transmitter, polled */
        end = e_panel_drain() == 1u ? MT1_QUIET_OK : MT1_QUIET_TIMEOUT;
        (void)sr_mask();
        mt1_quiet.polls = e_panel_st.drain_polls;
        mt1_quiet.end = end;
        return;
    }
#endif
    for (;;) {
        if (panel_idle()) {
            u32 sr = sr_mask();
            if (panel_idle()) {
                end = MT1_QUIET_OK;
                break;
            }
            sr_put(sr);
        }
        if (++polls >= QUIET_SPINS || DTCN0 - t0 > QUIET_TICKS) {
            (void)sr_mask();
            break;
        }
    }
    mt1_quiet.polls = polls;
    mt1_quiet.end = end;
}

/* a slot's name for the screen: printable ASCII up to the first NUL, up to a line's width; "SLOT nn" when empty */
void mt1_name(char *out, const char *name, u32 slot)
{
    u32 j = 0;
    for (u32 k = 0; k < 32u && j < MT1_MSG_COLS && name[k]; k++) {
        char c = name[k];
        out[j++] = c >= ' ' && c <= '~' ? c : '?';
    }
    if (!j) {
        for (u32 k = 0; txt_slot[k]; k++)
            out[j++] = txt_slot[k];
        out[j++] = (char)('0' + slot / 10u);
        out[j++] = (char)('0' + slot % 10u);
    }
    out[j] = 0;
}

/* a word of only digits, '.' and '-', with a '.' or a '-' in it: a version ("0.76.1") or a date ("11-28",
 * "2026-11-28") */
static int ver_or_date(const char *w, u32 n)
{
    u32 mark = 0;
    for (u32 i = 0; i < n; i++) {
        char c = w[i];
        if (c == '.' || c == '-')
            mark = 1;
        else if (c < '0' || c > '9')
            return 0;
    }
    return mark;
}

/* stage 1's lines under the bar before a chain (the User, 2026-11-28): OUT3 "BOOTING SLOT n", OUT4 the slot's name as
 * stored (its printable ASCII up to the first NUL) with the versions and dates at its end dropped (a Wishes build
 * names its slot "WISHES 0.76.1 11-28": the guest shows its own version and date after the reset); a name that is
 * nothing else stays whole; "" when the name is empty. Up to a line's width each. */
void mt1_slot_lines(char *out3, char *out4, const char *name, u32 slot)
{
    u32 j = 0, n = 0;
    for (u32 k = 0; txt_booting[k]; k++)
        out3[j++] = txt_booting[k];
    for (u32 k = 0; txt_slot[k]; k++)
        out3[j++] = txt_slot[k];
    if (slot >= 10u)
        out3[j++] = (char)('0' + slot / 10u % 10u);
    out3[j++] = (char)('0' + slot % 10u);
    out3[j] = 0;
    while (n < 32u && name[n])
        n++;
    for (u32 end = n; end;) {                       /* drop the last word while it is a version or a date */
        u32 w = end;
        while (w && name[w - 1u] != ' ')
            w--;
        if (!w || !ver_or_date(name + w, end - w))
            break;
        end = w - 1u;
        while (end && name[end - 1u] == ' ')
            end--;
        if (end)
            n = end;
    }
    j = 0;
    for (u32 k = 0; k < n && j < MT1_MSG_COLS; k++) {
        char c = name[k];
        out4[j++] = c >= ' ' && c <= '~' ? c : '?';
    }
    out4[j] = 0;
}

/* --- the record (progress.h) --- */

uint32_t mt_prog_crc(const void *p, uint32_t n)       /* CRC-32 (zlib's), a bit at a time: 60 bytes */
{
    const u8 *b = (const u8 *)p;
    u32 c = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        c ^= b[i];
        for (u32 k = 0; k < 8u; k++)
            c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

void mt_prog_put(uintptr_t at, const char *name, uint32_t pct)
{
    struct mt_prog r;
    u32 *w = (u32 *)&r;
    for (u32 i = 0; i < sizeof r / 4u; i++)
        w[i] = 0;
    r.magic = MT_PROG_MAGIC;
    r.version = MT_PROG_VERSION;
    r.pct = pct > 100u ? 100u : pct;
    r.split = MT_PROG_SPLIT;
    r.late = MT_PROG_LATE;
    for (u32 i = 0; i < MT_PROG_NAME - 1u && name[i]; i++)
        r.name[i] = name[i];
    r.crc = mt_prog_crc(&r, sizeof r - 4u);
    volatile u32 *d = (volatile u32 *)at;
    for (u32 i = 0; i < sizeof r / 4u; i++)
        d[i] = w[i];
}

/* the record R again at AT with its percent PCT (its split and late kept: they are the writer's, not ours) */
static void mt_prog_set(uintptr_t at, struct mt_prog *r, uint32_t pct)
{
    r->pct = pct > 100u ? 100u : pct;
    r->crc = mt_prog_crc(r, sizeof *r - 4u);
    volatile u32 *d = (volatile u32 *)at;
    for (u32 i = 0; i < sizeof *r / 4u; i++)
        d[i] = ((const u32 *)r)[i];
}

int mt_prog_get(uintptr_t at, struct mt_prog *out)
{
    const volatile u32 *s = (const volatile u32 *)at;
    u32 *w = (u32 *)out;
    for (u32 i = 0; i < sizeof *out / 4u; i++)
        w[i] = s[i];
    if (out->magic != MT_PROG_MAGIC || out->version != MT_PROG_VERSION || out->pct > 100u || out->split > 100u
        || out->late > 100u || out->crc != mt_prog_crc(out, sizeof *out - 4u))
        return -1;
    out->name[MT_PROG_NAME - 1u] = 0;
    return 0;
}

void mt_prog_wipe(uintptr_t at)
{
    volatile u32 *d = (volatile u32 *)at;
    for (u32 i = 0; i < sizeof(struct mt_prog) / 4u; i++)
        d[i] = 0;
}

/* the kernel's init: a guest it boots -> its percent; any other boot -> no record (a stale one never shows) */
void mt_prog_kernel(uint32_t booting)
{
    struct mt_prog r;
    if (booting && mt_prog_get(MT_PROG_AT, &r) == 0)
        mt_prog_set(MT_PROG_AT, &r, r.pct > r.split ? r.pct : r.split);
    else
        mt_prog_wipe(MT_PROG_AT);
}

/* the guest (guestbar.c mt_prog_guest, from normal.c): its decision point (AT_UI 0) draws the bar at the record's
 * late (or its percent if more: on the reset route both are where stage 1 left the bar, so it resumes there) and the
 * guest's OWN two LINES (the User, 2026-11-28: its name, its version and date, compiled in); its first UI pass (1) the
 * same at 100 %, then wipes the record. Nothing without a valid record and the kernel's word that it booted this
 * firmware. */
void mt_prog_guest_draw(const char *const *lines, uint32_t at_ui)
{
    struct mt_prog r;
    if (!mt_guest_booted(MT_PROG_UC) || mt_prog_get(MT_PROG_AT + MT_PROG_UC, &r))
        return;
    u32 pct = at_ui ? 100u : r.pct > r.late ? r.pct : r.late;
    mt1_show_bar(lines, 2, pct);
    if (at_ui)
        mt_prog_wipe(MT_PROG_AT + MT_PROG_UC);
    else
        mt_prog_set(MT_PROG_AT + MT_PROG_UC, &r, pct);
    mt1_msg.guest |= at_ui ? 2u : 1u;
}
