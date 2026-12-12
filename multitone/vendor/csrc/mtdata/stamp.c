/* Multitone's project stamp and the compatibility check (mtdata.h; the Multitone repository's spec/envelope.md 5
 * and 6, spec/data-rule.md 5, spec/identity.md).
 *
 * A member firmware, in order:
 *   1. at every project save (stock's project settings saver), before the settings' record is hashed:
 *        mt_uses_clear(&u); mt_uses_type(&u, t) for every sound's machine type; mt_uses_record(&u, ...) for every
 *        record it carries; then mt_stamp(settings_record, ..., MY_IDENTITY, &u, random8);
 *   2. right after stock wrote the project to its place (the working project, a slot): mt_stamp_sector(sector,
 *        tie, kernel_section) and write it to MT_STAMP_WS or MT_STAMP_SLOT(n);
 *   3. before stock reads a project (at power-on, before a LOAD): read the place's stamp sector and its first
 *        sector (the tie), mt_stamp_read, then mt_compatible(&me, ...): MT_OK goes on as stock would; anything else
 *        asks the user (spec/data-rule.md 5.2, 5.3).
 * Any read that fails, any stamp that does not check: the project counts as unstamped (MT_OK for a firmware that
 * opens stock's projects). A check never stops a boot. */
#include "mtdata.h"

static mt_u32 be16(const mt_u8 *p)
{
    return (mt_u32)p[0] << 8 | p[1];
}

static mt_u32 be32(const mt_u8 *p)
{
    return (mt_u32)p[0] << 24 | (mt_u32)p[1] << 16 | (mt_u32)p[2] << 8 | p[3];
}

static void put16(mt_u8 *p, mt_u32 v)
{
    p[0] = (mt_u8)(v >> 8);
    p[1] = (mt_u8)v;
}

static void put32(mt_u8 *p, mt_u32 v)
{
    p[0] = (mt_u8)(v >> 24);
    p[1] = (mt_u8)(v >> 16);
    p[2] = (mt_u8)(v >> 8);
    p[3] = (mt_u8)v;
}

static int same(const mt_u8 *a, const mt_u8 *b, mt_u32 n)
{
    mt_u32 k;

    for (k = 0; k < n; k++)
        if (a[k] != b[k])
            return 0;
    return 1;
}

/* CRC-32 (zlib's: reflected 0xEDB88320, initial and final all ones), a bit at a time: a few sectors per boot */
mt_u32 mt_crc32(const mt_u8 *p, mt_u32 n)
{
    mt_u32 c = 0xFFFFFFFFu, k, b;

    for (k = 0; k < n; k++) {
        c ^= p[k];
        for (b = 0; b < 8u; b++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c ^ 0xFFFFFFFFu;
}

/* -- identity ------------------------------------------------------------------------------------------------- */

/* an MTFW descriptor (spec/identity.md 3.4) -> the facts the checks need, pointing into it; -1 when it does not
 * check (its magic, layout, size or CRC) */
int mt_desc_self(const mt_u8 *d, mt_u32 bytes, struct mt_self *s)
{
    mt_u32 size, n_open, n_range;

    mt_u32 extra;
    if (bytes < 76u || be32(d) != MT_FW_MAGIC || (be16(d + 4) != 1u && be16(d + 4) != 2u))
        return -1;
    extra = be16(d + 4) == 2u ? 12u : 0u;     /* layout 2: the build date before the CRC (2026-11-28) */
    size = be16(d + 6);
    if (size < 76u || size > bytes || be32(d + size - 4u) != mt_crc32(d, size - 4u))
        return -1;
    n_range = be16(d + 50);
    n_open = be16(d + 68);
    if (n_open > 16u || 72u + MT_OPEN_ENTRY * n_open + 20u * n_range + extra + 4u != size)
        return -1;
    s->id = d + 8;
    s->number = be16(d + 8);
    s->types_run = d + 52;
    s->opens = d + 72;
    s->n_opens = n_open;
    return 0;
}

/* WHO (an identity body) inside one of S's open-list entries: the same brand and name, byte for byte, and its
 * version between the entry's min and max */
int mt_opens(const struct mt_self *s, const mt_u8 *who)
{
    mt_u32 k, v = be32(who + 4);

    for (k = 0; k < s->n_opens; k++) {
        const mt_u8 *e = s->opens + MT_OPEN_ENTRY * k;
        if (same(e, who + 8, 32u) && be32(e + 32) <= v && v <= be32(e + 36))
            return 1;
    }
    return 0;
}

/* a project with no stamp counts as Elektron . DN2 . 1.12 (spec/identity.md 2) */
static const mt_u8 unstamped[MT_ID_BODY] = {
    0, 0, 0, 0, 0x01, 0x0C, 0, 0,
    'E', 'l', 'e', 'k', 't', 'r', 'o', 'n', 0, 0, 0, 0, 0, 0, 0, 0,
    'D', 'N', '2', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/* -- USES ------------------------------------------------------------------------------------------------------ */

void mt_uses_clear(struct mt_uses *u)
{
    mt_u32 k;

    for (k = 0; k < 16u; k++)
        u->types[k] = 0;
    u->n = 0;
}

void mt_uses_type(struct mt_uses *u, mt_u32 type)
{
    if (type < 128u)
        u->types[type >> 3] |= (mt_u8)(0x80u >> (type & 7u));
}

static void uses_sec(struct mt_uses *u, mt_u32 number, mt_u32 must)
{
    mt_u32 k, j;

    for (k = 0; k < u->n && (u->sec[k] & MT_TAG_NUMBER) < number; k++)
        ;
    if (k < u->n && (u->sec[k] & MT_TAG_NUMBER) == number) {
        u->sec[k] |= (mt_u16)(must ? MT_TAG_MUST : 0u);
        return;
    }
    if (u->n >= MT_USES_MAX)
        return;                                                 /* (32 firmwares in one project: the rest unnamed) */
    for (j = u->n; j > k; j--)
        u->sec[j] = u->sec[j - 1u];
    u->sec[k] = (mt_u16)(number | (must ? MT_TAG_MUST : 0u));
    u->n++;
}

static int any_must(const mt_u8 *rec, mt_u32 len)
{
    mt_u32 k = 0;

    while (k + 4u <= len) {
        if (be16(rec + k) & MT_TAG_MUST)
            return 1;
        k += 4u + be16(rec + k + 2u);
    }
    return 0;
}

/* the sections of one record the project carries, into U (the kernel's own section is not counted) */
void mt_uses_record(struct mt_uses *u, const mt_u8 *rec, mt_u32 len, mt_u32 version)
{
    mt_u32 k = 0;

    if (!len || !mt_rec_valid(rec, len, version))
        return;
    if (version == 1u) {
        uses_sec(u, MT_SEC_WISHES, (mt_u32)any_must(rec, len));
        return;
    }
    while (k + 4u <= len) {
        mt_u32 t = be16(rec + k), n = be16(rec + k + 2u), number = t & MT_TAG_NUMBER;
        if (number != MT_SEC_KERNEL)
            uses_sec(u, number, (t & MT_TAG_MUST) || any_must(rec + k + 4u, n));
        k += 4u + n;
    }
}

static mt_u32 uses_bytes(const struct mt_uses *u, mt_u8 *out)
{
    mt_u32 k;

    for (k = 0; k < 16u; k++)
        out[k] = u->types[k];
    for (k = 0; k < u->n; k++)
        put16(out + 16u + 2u * k, u->sec[k]);
    return 16u + 2u * u->n;
}

/* -- the stamp ------------------------------------------------------------------------------------------------- */

/* one kernel field set to V unless it already holds exactly V -> the length, or -1 */
static int keep_or_put(mt_u8 *rec, mt_u32 len, mt_u32 *version, mt_u32 max, mt_u32 tag, const mt_u8 *v,
                       mt_u32 n)
{
    mt_u32 at, old;

    if (mt_field_find(rec, len, *version, MT_SEC_KERNEL, tag, &at, &old) && old == n && same(rec + at, v, n))
        return (int)len;
    return mt_field_put(rec, len, version, MT_SEC_KERNEL, tag, v, n, max);
}

int mt_stamp(mt_u8 *rec, mt_u32 len, mt_u32 *version, mt_u32 max, const mt_u8 *me, const struct mt_uses *u,
             const mt_u8 *seed8)
{
    mt_u8 uses[16u + 2u * MT_USES_MAX];
    mt_u32 at, old;
    int r = (int)len;

    if (!mt_rec_valid(rec, len, *version))
        return -1;                                              /* never edit around bytes we cannot read */
    if (!mt_field_find(rec, (mt_u32)r, *version, MT_SEC_KERNEL, MT_K_PID, &at, &old))
        r = mt_field_put(rec, (mt_u32)r, version, MT_SEC_KERNEL, MT_K_PID, seed8, 8u, max);
    if (r >= 0 && !mt_field_find(rec, (mt_u32)r, *version, MT_SEC_KERNEL, MT_K_MADE, &at, &old))
        r = mt_field_put(rec, (mt_u32)r, version, MT_SEC_KERNEL, MT_K_MADE, me, MT_ID_BODY, max);
    if (r >= 0)
        r = keep_or_put(rec, (mt_u32)r, version, max, MT_K_LAST, me, MT_ID_BODY);
    if (r >= 0)
        r = keep_or_put(rec, (mt_u32)r, version, max, MT_K_USES, uses, uses_bytes(u, uses));
    return r;
}

/* KSEC (the kernel's section, KLEN bytes; empty: no stamp) against what S runs -> MT_OK, or why not; the
 * project's LAST into LAST_OUT (MT_ID_BODY bytes) for the question's text */
int mt_compatible(const struct mt_self *s, const mt_u8 *ksec, mt_u32 klen, mt_u8 *last_out)
{
    mt_u32 at, n, k;
    const mt_u8 *who = unstamped;

    if (klen && mt_tlv_valid(ksec, klen) && mt_tlv_find(ksec, klen, MT_K_LAST, &at, &n) && n == MT_ID_BODY)
        who = ksec + at;
    for (k = 0; k < MT_ID_BODY; k++)
        last_out[k] = who[k];
    if (!mt_opens(s, who))
        return MT_NOT_LISTED;
    if (!klen || !mt_tlv_find(ksec, klen, MT_K_USES, &at, &n) || n < 16u || (n - 16u) % 2u)
        return MT_OK;
    for (k = 16u; k < n; k += 2u) {
        mt_u32 e = be16(ksec + at + k), number = e & MT_TAG_NUMBER;
        if ((e & MT_TAG_MUST) && number != MT_SEC_KERNEL && number != s->number)
            return MT_MUST;
    }
    for (k = 0; k < 16u; k++)
        if (ksec[at + k] & (mt_u8)~s->types_run[k])
            return MT_TYPES;
    return MT_OK;
}

/* -- the +Drive stamps (MTWS) ---------------------------------------------------------------------------------- */

int mt_stamp_sector(mt_u8 *sec, mt_u32 tie, const mt_u8 *ksec, mt_u32 klen)
{
    mt_u32 k;

    if (klen > MT_REC_MAX)
        return -1;
    for (k = 0; k < 512u; k++)
        sec[k] = 0;
    put32(sec, MT_STAMP_MAGIC);
    put16(sec + 4, 1u);
    put16(sec + 6, klen);
    put32(sec + 8, tie);
    for (k = 0; k < klen; k++)
        sec[12u + k] = ksec[k];
    put32(sec + 12u + klen, mt_crc32(sec, 12u + klen));
    return 0;
}

/* -> 1 and the kernel's section inside SEC when it checks and its tie is TIE (the place was not written since by a
 * firmware without the kernel), 0 otherwise */
int mt_stamp_read(const mt_u8 *sec, mt_u32 tie, const mt_u8 **ksec, mt_u32 *klen)
{
    mt_u32 n = be16(sec + 6);

    if (be32(sec) != MT_STAMP_MAGIC || be16(sec + 4) != 1u || n > MT_REC_MAX
        || be32(sec + 12u + n) != mt_crc32(sec, 12u + n) || be32(sec + 8) != tie || !mt_tlv_valid(sec + 12, n))
        return 0;
    *ksec = sec + 12;
    *klen = n;
    return 1;
}
