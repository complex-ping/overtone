/* Overtone as a Multitone member: Wishes' test channel (vendor/csrc/devtest: devtest.c and whitelist.c, unchanged,
 * w0ts), so tools/dn2tools (TestChannel, the keys, the screen) and dn2-wishes' scripts/remote_yes.py work against the
 * member as they do against Wishes, RIFT and Multitone's stage 1. The wire: SysEx F0 00 20 3C 7D 01, commands 33..42,
 * USB only (dn2-wishes docs/guides/tools/remote-ui-protocol.md). w0ts; the pattern of dn2-wishes csrc/multitone/s1dbg.c.
 *
 * devtest.c is built as stage 1 builds it (DT_STAGE1): BUILDINFO, SWITCH, PEEK (whitelist.c: the DDR, the SRAM's first
 * 64 KB, the TDM window), COUNTERS, TRACE, STATE, SCREEN (stock's frame buffers), ARM and KEY. Not built: the CPU
 * profiler, the debug monitor and the fault record (PROFILE and MONITOR answer status 2; BUILDINFO's capabilities say
 * so), the glass inverted while armed. BUILDINFO's label is therefore stage 1's, "mt-stage1"; its version is the
 * member's ("1.15", MOD_VERSION) and its identity the CRC of this chunk's code and constants.
 *
 *   ovm_rx    from the SysEx router's hook (ovmt.S ovm_rx_hook, the MIDI task), every message: the firmware receiver
 *             (7D 03, guestrx.c mt_rx) first, then the test channel (7D 01); the message goes on to stock after both,
 *             as before (stock's router has nothing for either)
 *   ovm_dbg_poll  from the UI loop's redraw test (ovmt.c ovm_poll), every pass: devtest.c's dt_poll (the queued
 *             keys, their release, the auto-disarm)
 *
 * REMOTE CONTROL (ovset.c set_remote) OFF: only the reads that show nothing answer (devtest.c off_ok), and an armed
 * channel disarms. Nothing here writes flash, the +Drive or the frame. */
#include "devtest.h"

#define RQ_MAX 160u
#define SX_LEN 6u
#define SYSEX_SEND ((int (*)(const u8 *, u32, void *, u32))0x401236D2u)  /* stock's sender (buf, len, abort*, port) */
#define PORT_USB 2u

extern u32 dt_rx(u32 cmd, const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st);
extern int dt_poll(void);
int mt_rx(const u8 *msg, u32 len, u32 source);  /* (guestrx.c) */

/* what devtest.c takes from Wishes */
u8 ins_sel[16][2] __attribute__((section(".data")));    /* no inserts: STATE's 32 bytes are zero */

int smp_dsp_load(void)
{
    return 0;                                     /* (COUNTERS' DSP maximum stays 0: no sample link here) */
}

void put32(u8 *p, u32 v)
{
    p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}

u32 get32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

void mon_poll(void)
{
}

u32 mon_rx(const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st)
{
    (void)rq; (void)n; (void)rp;
    *st = 2;                                      /* no debug monitor */
    return r;
}

u32 prof_rx(const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st)
{
    (void)rq; (void)n; (void)rp;
    *st = 2;                                      /* no profiler */
    return r;
}

static const u8 sx_hdr[SX_LEN] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x01};
static u8 rq[RQ_MAX];                             /* (BSS: the platform loader zeroes it) */
static u8 rp[RQ_MAX];
static u8 tx[8u + RQ_MAX * 8u / 7u + 8u];

static u32 unpack7(const u8 *src, u32 n, u8 *dst, u32 room)
{
    u32 out = 0;
    while (n) {
        u8 top = *src++;
        n--;
        for (int k = 0; k < 7 && n; k++) {
            u8 b = *src++ & 0x7F;
            n--;
            if (top & (0x40 >> k))
                b |= 0x80;
            if (out < room)
                dst[out++] = b;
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
                top |= 0x40 >> k;
            dst[out++] = b & 0x7F;
        }
        *head = top;
    }
    return out;
}

/* the test channel's request -> its one reply; anything else is left alone */
__attribute__((optimize("no-jump-tables")))
static void dbg_rx(const u8 *msg, u32 len, u32 source)
{
    if (source != 2u && source != 4u)
        return;                                   /* USB only */
    if (len < 10u || len > 7u + (RQ_MAX * 8u) / 7u || msg[len - 1u] != 0xF7)
        return;
    for (u32 k = 0; k < SX_LEN; k++)
        if (msg[k] != sx_hdr[k])
            return;
    u32 n = unpack7(msg + SX_LEN, len - 7u, rq, RQ_MAX);
    if (n < 3u)
        return;
    u8 cmd = rq[2];
    u32 r = 4;
    rp[0] = rq[0];
    rp[1] = rq[1];
    rp[2] = cmd | 0x80u;
    rp[3] = 0;
    if ((cmd >= 33u && cmd <= 43u && cmd != 39u) || cmd == 80u)
        r = dt_rx(cmd, rq, n, rp, r, &rp[3]);
    else
        rp[3] = 2;                                /* HELLO, TLM, the sample link's commands: not here */
    for (u32 k = 0; k < SX_LEN; k++)
        tx[k] = sx_hdr[k];
    u32 m = SX_LEN + pack7(rp, r, tx + SX_LEN);
    tx[m++] = 0xF7;
    SYSEX_SEND(tx, m, 0, PORT_USB);
}

void ovm_rx(const u8 *msg, u32 len, u32 source)
{
    if (!mt_rx(msg, len, source))
        dbg_rx(msg, len, source);
}

int ovm_dbg_poll(void)
{
    return dt_poll();
}
