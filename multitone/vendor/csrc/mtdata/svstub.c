/* A guest's side of Multitone's services (services.h): the check, once a boot (the forwarders: svstub.S, 8 bytes
 * each). No
 * service (no stage 1, a stage 1 without services, a broken chunk, an entry not offered): every forwarder answers
 * "nothing" and calls nothing (identity 0, sidecar not written, SIDECAR status 1: guestrx.c sets it first, USED IN no
 * identity yet). What the
 * User is told is svneed.c's (Wishes), at the moment he asks for something that needs a service. Built into Wishes'
 * page chunk and stage 1's debug chunk. */
#include "services.h"

#define D_ __attribute__((section(".data")))
#define SV ((const struct mt_sv_head *)MT_SV_AT)

static int sv_why D_ = -1;              /* -1 not checked; else MT_SV_OK, MT_SV_NONE (no table), MT_SV_BROKEN */

int mt_sv_check(void)
{
    int why = sv_why;
    if (why < 0) {
        const struct mt_sv_head *h = SV;
        why = MT_SV_NONE;
        if (h->magic == MT_SV_MAGIC && h->version >> 16 == MT_SV_MAJOR) {
            why = MT_SV_BROKEN;
            if (h->count <= 64u && h->len >= MT_SV_BODY + 8u * h->count && h->len <= MT_SV_MAX
                && mt_crc32((const mt_u8 *)h + MT_SV_BODY, h->len - MT_SV_BODY) == h->crc)
                why = MT_SV_OK;
        }
        sv_why = why;                   /* (two tasks may both check: the same answer) */
    }
    return why;
}

/* the table when entry F is offered (inside the chunk, its caps bit 0), else 0 */
const struct mt_sv_head *mt_sv(mt_u32 f)
{
    const struct mt_sv_head *h = SV;
    mt_u32 o = f << 3;
    __asm__("" : "+d"(o));              /* (an 8-byte stride as a pointer: no scale-8 index, which the ColdFire lacks) */
    const struct mt_sv_ent *e = (const struct mt_sv_ent *)((const mt_u8 *)h->e + o);
    return mt_sv_check() == MT_SV_OK && f < h->count && (e->caps & 1u)
           && (mt_u32)e->fn - MT_SV_AT - MT_SV_BODY < h->len - MT_SV_BODY ? h : 0;   /* (its code inside the chunk) */
}
