/* Multitone's check of a slot project before it loads (slotchk.h). */
#include "slotchk.h"

static mt_u32 be32(const mt_u8 *p)
{
    return (mt_u32)p[0] << 24 | (mt_u32)p[1] << 16 | (mt_u32)p[2] << 8 | p[3];
}

/* the one definition of a slot's first sector (boot.c's slot stamp reads it too) */
mt_u32 mt_slot_sector(mt_u32 n)
{
    if (n < 128u)
        return (n + 11u) * 0x8000u;             /* stock's 0x4012d7c2: ((n + 11) << 24) >> 9 */
    if (n == 128u)
        return 0x50000u;                        /* the temp slot */
    return 0;
}

mt_u32 mt_slot_tie(const mt_u8 *head)
{
    return mt_crc32(head, 512u);
}

int mt_slot_used(const mt_u8 *head)
{
    mt_u32 m = be32(head);

    return m == MT_SLOT_MAGIC || m == 0x444E3150u || m == 0x44543150u;    /* stock's, DN1P, DT1P */
}

int mt_slot_verdict(const struct mt_self *me, const mt_u8 *head, const mt_u8 *stamp, mt_u8 *last_out)
{
    static const mt_u8 none[1] = {0};
    const mt_u8 *ksec = none;
    mt_u32 klen = 0, k;

    for (k = 0; k < MT_ID_BODY; k++)
        last_out[k] = 0;
    if (!head || !mt_slot_used(head))
        return MT_OK;                           /* not read, or empty: stock makes a new project, nothing to ask */
    if (!stamp || !mt_stamp_read(stamp, mt_slot_tie(head), &ksec, &klen)) {
        ksec = none;                            /* unstamped: as stock 1.12's own project (mt_compatible) */
        klen = 0;
    }
    return mt_compatible(me, ksec, klen, last_out);
}

static mt_u32 put_text(char *o, mt_u32 at, mt_u32 room, const char *s)
{
    while (*s && at < room)
        o[at++] = *s++;
    return at;
}

static mt_u32 put_dec(char *o, mt_u32 at, mt_u32 room, mt_u32 v)
{
    char d[4];
    mt_u32 n = 0;

    do {
        d[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && n < 3u);
    while (n && at < room)
        o[at++] = d[--n];
    return at;
}

/* "MADE WITH " NAME " " major.minor[.patch]: the version first measured, so the name gives way, never the version */
void mt_slot_line(const mt_u8 *last, char *out)
{
    char ver[16];
    mt_u32 v = be32(last + 4), nv = 0, room = MT_QLINE - 1u, at, k, name_room;
    const mt_u8 *name = last + 24;

    nv = put_dec(ver, nv, sizeof ver - 1u, v >> 24);
    ver[nv++] = '.';
    nv = put_dec(ver, nv, sizeof ver - 1u, v >> 16 & 0xFFu);
    if (v >> 8 & 0xFFu) {
        ver[nv++] = '.';
        nv = put_dec(ver, nv, sizeof ver - 1u, v >> 8 & 0xFFu);
    }
    ver[nv] = 0;
    at = put_text(out, 0, room, "MADE WITH ");
    name_room = room - at > nv + 1u ? room - at - nv - 1u : 0;
    for (k = 0; k < 16u && k < name_room && name[k]; k++) {
        char c = (char)name[k];
        out[at++] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : (c >= 0x20 && c < 0x7F ? c : '?');
    }
    if (at < room)
        out[at++] = ' ';
    at = put_text(out, at, room, ver);
    out[at] = 0;
}

void mt_ro_mark(mt_u32 *set, mt_u32 n)
{
    if (n < MT_SLOTS_STOCK - 1u)                /* (the temp slot is never read-only) */
        set[n >> 5] |= 1u << (n & 31u);
}

int mt_ro_has(const mt_u32 *set, mt_u32 n)
{
    return n < MT_SLOTS_STOCK - 1u && (set[n >> 5] >> (n & 31u) & 1u);
}
