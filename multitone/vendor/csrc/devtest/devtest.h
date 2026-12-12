/* The test channel (docs/guides/tools/remote-ui.md, spec docs/guides/tools/remote-ui-protocol.md): SysEx commands 33..42 on the
 * sample link's channel (link.c smp_rx), a TEST BUILD only. Read-only telemetry, whitelisted runtime
 * switches, the screen's readout, and key / encoder injection (disarmed at boot). */
#ifndef DEVTEST_H
#define DEVTEST_H

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define DT_PROTO 1                              /* the test channel's protocol version (BUILDINFO) */

/* the runtime switches (whitelist.c dt_switches: name, bounds, default; the only words SWITCH writes) */
#define DT_SW_HOLD     0                        /* DRONE's HOLD latch (hold.c hold_on): 0 off, 1 on */
#define DT_SW_LABELS   1                        /* the load labels' events (meter.c icons_live): 0 off, 1 on */
#define DT_SW_ARMTIME  2                        /* seconds without a command before injection disarms */
#define DT_SW_OBCACHE  3                        /* (2026-11-29) Overbridge's packet builder reads the receive half through
                                                   the cached alias, each line pushed first (csrc/obfast): 0 off, 1 on.
                                                   csrc/obfast/hooks.S reads it at dt_sw + 4 * 3 */
#define DT_SW_N        4

extern volatile u32 dt_sw[DT_SW_N];

struct dt_switch { char name[8]; u32 min, max, def; };
extern const struct dt_switch dt_switches[DT_SW_N];
extern const u32 dt_peek_ranges[];              /* lo, hi pairs */
extern const u32 dt_peek_n;                     /* pairs */


/* what the debug monitor (monitor.c, command 80) takes from the channel: the trace, the arm state, the clock */
extern void dt_trace(u32 kind, u32 a, u32 b);
extern u32 dt_state_bits(void);                 /* bit 1 armed, bit 0 armed destructive */
extern void dt_touch(void);                     /* a command: the auto-disarm clock restarts */
extern u32 dt_now(void);                        /* the panel tick, unwrapped */
extern u32 mon_rx(const u8 *rq, u32 n, u8 *rp, u32 r, u8 *st);
extern void mon_poll(void);

#endif
