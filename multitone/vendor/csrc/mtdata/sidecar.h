/* The sample sidecar, format MTSP (the Multitone repository's spec/sample-sidecar.md; its Python reference is
 * conformance/mtkit/sidecar.py): which samples a saved project uses, each by its identity (lookup3_dt2.h), one place of
 * 64 sectors per project slot, tied to the slot's first sector. Plain C, no library, no global state; the caller gives
 * the +Drive (struct mt_io) and its buffers. Shared by Wishes (the writer, SIDECAR, USED IN: csrc/sampler/ident.c)
 * and stage 1 (the empty sidecar, SIDECAR: csrc/multitone/s1sp.c). Small on purpose: Wishes' image is nearly full. */
#ifndef MTDATA_SIDECAR_H
#define MTDATA_SIDECAR_H

#include "boot.h"                               /* struct mt_io, mt_slot_sector, mt_slot_tie, mt_slot_used, mt_crc32 */

#define MT_SP_FIRST     0x4D8100u
#define MT_SP_PLACE(n)  (MT_SP_FIRST + 64u * (n))
#define MT_SP_PLACES    129u                    /* 0..127 the project slots, 128 stock's temp slot */
#define MT_SP_MAGIC     0x4D545350u             /* 'MTSP' */
#define MT_SP_H         64u
#define MT_SP_E         32u
#define MT_SP_NMAX      768u
#define MT_SP_LMAX      (64u * 512u)
#define MT_SP_LEN(n)    (MT_SP_H + (n) * MT_SP_E + 4u)

/* header flags (4.2) */
#define MT_SP_POOLS     0x01u
#define MT_SP_ENGINES   0x02u
#define MT_SP_REFS      0x04u
#define MT_SP_PENDING   0x08u
#define MT_SP_MORE      0x10u
/* entry flags (4.3) */
#define MT_SP_POOL      0x01u
#define MT_SP_DIRECT    0x02u
#define MT_SP_REFERENCED 0x04u
#define MT_SP_NOHASH    0x08u
#define MT_SP_NOTPCM16  0x10u
#define MT_SP_LIBRARY   0x20u

/* SIDECAR's states (6.1) */
#define MT_SP_CURRENT   0u
#define MT_SP_NONE      1u
#define MT_SP_STALE     2u
#define MT_SP_EMPTY     3u
#define MT_SP_BAD       4u
#define MT_SP_IOFAIL    5u                      /* not a state: a read failed (the command's status 3) */

struct mt_sp_head {
    mt_u32 tie, writer, flags, version, saves, n, place;
    const mt_u8 *pid;                           /* 8 bytes, 0: none (zeros) */
};

/* the 64-byte header into SC (the sidecar's first bytes) */
void mt_sp_head_put(mt_u8 *sc, const struct mt_sp_head *h);
/* entry I (0..n-1) into SC: hash, size, flags, channels, where, a name (up to 20 characters, NUL ends it) */
void mt_sp_entry_put(mt_u8 *sc, mt_u32 i, mt_u32 hash, mt_u32 size, mt_u32 flags, mt_u32 channels, mt_u32 where,
                     const char *name);
/* SC (header and entries in place, zeros after them to the last sector's end) sealed with its CRC and written to
 * place SC's byte 40: the sectors after the first, then the first (rule 3). -> 0, or -1 */
int mt_sp_store(const struct mt_io *io, mt_u8 *sc);
/* the state of place PLACE against its slot now (6.1); *L its length for CURRENT and STALE, else 0. BUF ends holding
 * the place's first sector when the state is CURRENT or STALE */
mt_u32 mt_sp_state(const struct mt_io *io, mt_u32 place, mt_u8 *buf, mt_u32 *len);
/* up to MAX bytes of the sidecar of length L from offset OFF into OUT -> the count, or -1 (a read failed) */
int mt_sp_bytes(const struct mt_io *io, mt_u32 place, mt_u32 len, mt_u32 off, mt_u8 *buf, mt_u8 *out, mt_u32 max);
/* USED IN: place PLACE's whole sidecar read into SC (MT_SP_LMAX bytes), checked (current, its CRC) and searched for the
 * identity (HASH, SIZE): -> 1 listed, 0 not listed, -1 unknown (not current, broken, PENDING without it), -2 a read
 * failed */
int mt_sp_lists(const struct mt_io *io, mt_u32 place, mt_u8 *sc, mt_u32 hash, mt_u32 size);

/* 7D 03 command 16, SIDECAR (spec/sample-sidecar.md 6.1): ARGS (N bytes: u8 place, u16 offset) -> the reply's data in
 * OUT (u8 state, u32 L, then up to 128 bytes of the sidecar from offset when the state is current or stale), its
 * length; *ST the status: 0, 1 a short request or a place above 128, 3 a +Drive read failed. BUF: one sector */
#define MT_SP_CMD 16u
#define MT_SP_CHUNK 128u
mt_u32 mt_sp_cmd(const struct mt_io *io, const mt_u8 *args, mt_u32 n, mt_u8 *out, mt_u8 *buf, mt_u8 *st);

#endif
