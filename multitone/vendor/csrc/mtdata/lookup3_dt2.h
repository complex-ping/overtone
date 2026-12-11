/* A sample's identity, the Multitone standard: the Digitakt II's own (the Multitone repository's
 * spec/sample-identity.md; its Python reference is conformance/mtkit/sampleid.py).
 *
 *     hash = lookup3(H64 || PCM || 16 zero bytes) | 1      size = 64 + PCM bytes
 *
 * H64 is the DT2's 64-byte sample header, PCM the interleaved int16 frames, both big-endian. lookup3 is Bob Jenkins'
 * public-domain lookup3.c over big-endian 32-bit words (hashbig), every state word 0x43FA243A at the start and no
 * length term; 0 bytes fed return c unmixed. Checked against DT2 OS 1.17's own routine (0x4015b1e8) in the emulator
 * (scripts/dt2_sample_identity.py).
 *
 * Streaming: init, then update with pieces of any size (a 64 KiB chunk, a sector), then value. Plain C, no library,
 * no global state, any alignment; ColdFire-safe (no 8-byte-strided array, no float). */
#ifndef LOOKUP3_DT2_H
#define LOOKUP3_DT2_H

#include "mtdata.h"

#define MT_SID_STATE 0x43FA243Au        /* 0xDEADBEEF + 0x654C654B ("eLeK") */
#define MT_SID_HEADER 64u
#define MT_SID_TRAILER 16u
#define MT_SID_RATE 48000u
#define MT_SID_LOOP_NONE 0x7Fu          /* the header's loop type: 0x7F no loop, 0x00 forward */

struct mt_l3 {
    mt_u32 a, b, c;
    mt_u32 held;                        /* bytes in hold: 0..12; the last 1..12 bytes always wait for value() */
    mt_u8 hold[12];
};

void mt_l3_init(struct mt_l3 *s);
void mt_l3_update(struct mt_l3 *s, const mt_u8 *p, mt_u32 n);
mt_u32 mt_l3_value(const struct mt_l3 *s);
mt_u32 mt_l3(const mt_u8 *p, mt_u32 n);                    /* the whole message at once */

/* H64: type 0, stereo = channels - 1, the PCM byte count, 48000, loop start, loop end, loop type, the rest zero.
 * -> 0, or -1 for channels not 1 or 2, or a byte count that is not whole frames */
int mt_sid_header(mt_u8 h[64], mt_u32 channels, mt_u32 pcm_bytes, mt_u32 loop_start, mt_u32 loop_end,
                  mt_u32 loop_type);

/* the identity of frames passed in pieces: begin (feeds H64), feed each piece of big-endian PCM, end (feeds the
 * trailer; -> the hash with bit 0 set). size is 64 + the PCM bytes, the caller's to know. */
int mt_sid_begin(struct mt_l3 *s, mt_u32 channels, mt_u32 pcm_bytes, mt_u32 loop_start, mt_u32 loop_end,
                 mt_u32 loop_type);
void mt_sid_feed(struct mt_l3 *s, const mt_u8 *pcm_be, mt_u32 n);
mt_u32 mt_sid_end(struct mt_l3 *s);

/* one call: the frames in one buffer, the DT2 recorder's loop fields (0, 0, no loop); -> the hash, 0 on bad input */
mt_u32 mt_sid_identity(const mt_u8 *pcm_be, mt_u32 pcm_bytes, mt_u32 channels, mt_u32 *size);

#endif
