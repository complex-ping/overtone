/* Multitone's item record (mtdata.h; the Multitone repository's spec/envelope.md): the hash, the fields, the link,
 * and one firmware's section inside the shared envelope.
 *
 * Who calls what, in a member firmware:
 *   - at an item's LOAD (stock's loader, after it read the stored item): mt_link_decode on the item's 14 bytes, then
 *     the record from its cell (h0, h1), read as the link's version says;
 *   - to read a value: mt_field_find(rec, len, version, MY_NUMBER, tag, ...);
 *   - to change one: mt_field_put(...), which keeps every other firmware's section byte for byte and spells the
 *     result as spec/envelope.md 3 says (it updates VERSION);
 *   - at the item's SAVE: mt_hash, file the record in its cell, mt_link_encode with that version.
 *
 * Nothing here keeps state: two tasks may call it on two buffers at once. */
#include "mtdata.h"

#define P1 2654435761u
#define P2 2246822519u
#define P3 3266489917u
#define P4 668265263u
#define P5 374761393u
#define TAG4(a, b, c, d) (((mt_u32)(a) << 24) | ((mt_u32)(b) << 16) | ((mt_u32)(c) << 8) | (mt_u32)(d))
#define SEED0 TAG4('W', 'I', 'S', 'H')
#define SEED1 TAG4('N', '2', 'M', 'X')

static mt_u32 rotl(mt_u32 x, mt_u32 r)
{
    return x << r | x >> (32u - r);
}

static mt_u32 le32(const mt_u8 *p)
{
    return (mt_u32)p[0] | (mt_u32)p[1] << 8 | (mt_u32)p[2] << 16 | (mt_u32)p[3] << 24;
}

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

static mt_u32 round32(mt_u32 v, mt_u32 lane)
{
    return rotl(v + lane * P2, 13) * P1;
}

/* xxHash32 (Yann Collet's, BSD-2), the reference algorithm with byte reads (a record sits at any alignment) */
mt_u32 mt_xxh32(const mt_u8 *p, mt_u32 n, mt_u32 seed)
{
    mt_u32 k = 0, h;

    if (n >= 16u) {
        mt_u32 v1 = seed + P1 + P2, v2 = seed + P2, v3 = seed, v4 = seed - P1;
        do {
            v1 = round32(v1, le32(p + k));
            v2 = round32(v2, le32(p + k + 4u));
            v3 = round32(v3, le32(p + k + 8u));
            v4 = round32(v4, le32(p + k + 12u));
            k += 16u;
        } while (k + 16u <= n);
        h = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18);
    } else
        h = seed + P5;
    h += n;
    for (; k + 4u <= n; k += 4u)
        h = rotl(h + le32(p + k) * P3, 17) * P4;
    for (; k < n; k++)
        h = rotl(h + p[k] * P5, 11) * P1;
    h ^= h >> 15;
    h *= P2;
    h ^= h >> 13;
    h *= P3;
    h ^= h >> 16;
    return h;
}

/* a record's name: two xxHash32 of its bytes, seeds 'WISH' and 'N2MX' */
void mt_hash(const mt_u8 *rec, mt_u32 len, mt_u32 *h0, mt_u32 *h1)
{
    *h0 = mt_xxh32(rec, len, SEED0);
    *h1 = mt_xxh32(rec, len, SEED1);
}

/* -- fields ---------------------------------------------------------------------------------------------------- */

/* -> 1 when REC is whole fields, tags strictly ascending */
int mt_tlv_valid(const mt_u8 *rec, mt_u32 len)
{
    mt_u32 at = 0, last = 0, first = 1;

    while (at < len) {
        mt_u32 tag, n;
        if (len - at < 4u)
            return 0;
        tag = be16(rec + at);
        n = be16(rec + at + 2u);
        if (n > len - at - 4u || (!first && tag <= last))
            return 0;
        last = tag;
        first = 0;
        at += 4u + n;
    }
    return 1;
}

/* -> 1 and where TAG's value is (and its length), or 0 and where its field would go */
int mt_tlv_find(const mt_u8 *rec, mt_u32 len, mt_u32 tag, mt_u32 *at, mt_u32 *vlen)
{
    mt_u32 k = 0;

    while (k + 4u <= len) {
        mt_u32 t = be16(rec + k), n = be16(rec + k + 2u);
        if (t == tag) {
            *at = k + 4u;
            *vlen = n;
            return 1;
        }
        if (t > tag)
            break;
        k += 4u + n;
    }
    *at = k;
    *vlen = 0;
    return 0;
}

static void move_bytes(mt_u8 *rec, mt_u32 to, mt_u32 from, mt_u32 n)
{
    mt_u32 k;

    if (to < from)
        for (k = 0; k < n; k++)
            rec[to + k] = rec[from + k];
    else
        for (k = n; k-- > 0;)
            rec[to + k] = rec[from + k];
}

/* REC[pos, pos + cut) replaced by a field TAG / V (none when VLEN is 0, the tag ignored); the bytes after it move.
 * The caller has checked the room. -> the new length */
static mt_u32 splice(mt_u8 *rec, mt_u32 len, mt_u32 pos, mt_u32 cut, mt_u32 tag, const mt_u8 *v, mt_u32 vlen)
{
    mt_u32 add = vlen ? 4u + vlen : 0u, k;

    move_bytes(rec, pos + add, pos + cut, len - (pos + cut));
    if (add) {
        put16(rec + pos, tag);
        put16(rec + pos + 2u, vlen);
        for (k = 0; k < vlen; k++)
            rec[pos + 4u + k] = v[k];
    }
    return len - cut + add;
}

/* TAG set to V (VLEN bytes; 0 removes the field), in place; REC has room for MAX bytes.
 * -> the new length, or -1 when it would not fit (REC unchanged) */
int mt_tlv_put(mt_u8 *rec, mt_u32 len, mt_u32 tag, const mt_u8 *v, mt_u32 vlen, mt_u32 max)
{
    mt_u32 at, old;
    int found;

    if (tag > 0xFFFFu || vlen > 0xFFFFu)
        return -1;
    found = mt_tlv_find(rec, len, tag, &at, &old);
    if (!found && !vlen)
        return (int)len;
    if (vlen && len - (found ? 4u + old : 0u) + 4u + vlen > max)
        return -1;
    return (int)splice(rec, len, found ? at - 4u : at, found ? 4u + old : 0u, tag, v, vlen);
}

/* -- the link -------------------------------------------------------------------------------------------------- */

mt_u32 mt_link_check(mt_u32 head, mt_u32 h0, mt_u32 h1, mt_u32 len)
{
    mt_u32 x = mt_xxh32((const mt_u8 *)0, 0, head ^ h0 ^ rotl(h1, 7) ^ len << 16);
    return (x ^ x >> 16) & 0xFFFFu;
}

/* -> the link's version (1 or 2), or 0 when the 14 bytes are no link this reader takes (stock's zeros, another
 * format's bytes, a later version) */
int mt_link_decode(const mt_u8 *b, struct mt_link *k)
{
    mt_u32 head = be16(b);

    if (b[0] != MT_LINK_MAGIC || (b[1] != 1u && b[1] != 2u))
        return 0;
    k->h0 = be32(b + 2);
    k->h1 = be32(b + 6);
    k->len = be16(b + 10);
    k->version = b[1];
    if (!k->len || k->len > MT_REC_MAX || be16(b + 12) != mt_link_check(head, k->h0, k->h1, k->len))
        return 0;
    return (int)k->version;
}

void mt_link_encode(mt_u8 *b, const struct mt_link *k)
{
    mt_u32 head = MT_LINK_MAGIC << 8 | k->version;

    put16(b, head);
    put32(b + 2, k->h0);
    put32(b + 6, k->h1);
    put16(b + 10, k->len);
    put16(b + 12, mt_link_check(head, k->h0, k->h1, k->len));
}

/* -- sections -------------------------------------------------------------------------------------------------- */

/* the envelope's top-level field of firmware NUMBER -> 1, its value's place and length (and its tag) */
static int top_find(const mt_u8 *rec, mt_u32 len, mt_u32 number, mt_u32 *at, mt_u32 *n, mt_u32 *tag)
{
    mt_u32 k = 0;

    while (k + 4u <= len) {
        mt_u32 t = be16(rec + k), m = be16(rec + k + 2u);
        if (k + 4u + m > len)
            return 0;
        if ((t & MT_TAG_NUMBER) == number) {
            *at = k + 4u;
            *n = m;
            *tag = t;
            return 1;
        }
        k += 4u + m;
    }
    return 0;
}

int mt_sec_find(const mt_u8 *rec, mt_u32 len, mt_u32 version, mt_u32 number, mt_u32 *at, mt_u32 *n)
{
    mt_u32 tag;

    if (version == 1u) {
        *at = 0;
        *n = len;
        return number == MT_SEC_WISHES && len > 0;
    }
    return version == 2u && top_find(rec, len, number, at, n, &tag);
}

int mt_field_find(const mt_u8 *rec, mt_u32 len, mt_u32 version, mt_u32 number, mt_u32 tag, mt_u32 *at,
                  mt_u32 *vlen)
{
    mt_u32 s, n;

    if (!mt_sec_find(rec, len, version, number, &s, &n) || !mt_tlv_find(rec + s, n, tag, at, vlen))
        return 0;
    *at += s;
    return 1;
}

/* version 1 -> 2: the record becomes the envelope { 3: the record } -> the new length, or -1 (no room) */
static int wrap(mt_u8 *rec, mt_u32 len, mt_u32 max)
{
    if (!len)
        return 0;
    if (len + 4u > max || len > 0xFFFFu)
        return -1;
    move_bytes(rec, 4u, 0u, len);
    put16(rec, MT_SEC_WISHES);
    put16(rec + 2u, len);
    return (int)(len + 4u);
}

/* version 2 -> 1 when the envelope holds section 3 alone, unflagged (spec/envelope.md 3: such a record is spelt as
 * version 1, so readers of version 1 keep reading it) -> the length, *VERSION updated */
static mt_u32 respell(mt_u8 *rec, mt_u32 len, mt_u32 *version)
{
    mt_u32 n;

    if (len == 0u) {
        *version = 1u;
        return 0;
    }
    if (len >= 4u && be16(rec) == MT_SEC_WISHES && (n = be16(rec + 2u)) == len - 4u) {
        move_bytes(rec, 0u, 4u, n);
        *version = 1u;
        return n;
    }
    return len;
}

/* the top-level field of firmware NUMBER, where it is or where it would go (tags ascending; an existing section
 * keeps its flag bits, a new one has none) */
static mt_u32 top_slot(const mt_u8 *rec, mt_u32 len, mt_u32 number)
{
    mt_u32 k = 0;

    while (k + 4u <= len && be16(rec + k) < number)
        k += 4u + be16(rec + k + 2u);
    return k;
}

int mt_field_put(mt_u8 *rec, mt_u32 len, mt_u32 *version, mt_u32 number, mt_u32 tag, const mt_u8 *v,
                 mt_u32 vlen, mt_u32 max)
{
    mt_u32 s, n, stag, fat, old, cut, add, p;
    int found, r;

    if (!number || number > MT_TAG_NUMBER || tag > 0xFFFFu || vlen > 0xFFFFu || len > max)
        return -1;
    if (*version == 1u && number == MT_SEC_WISHES)
        return mt_tlv_put(rec, len, tag, v, vlen, max);          /* Wishes' own field in a version 1 record */
    if (*version != 1u && *version != 2u)
        return -1;
    if (*version == 1u) {
        if (!vlen)
            return (int)len;                                    /* nothing to remove */
        if (len + (len ? 4u : 0u) + 8u + vlen > max)
            return -1;                                          /* checked before the wrap: a refusal changes nothing */
        if ((r = wrap(rec, len, max)) < 0)
            return -1;
        len = (mt_u32)r;
        *version = 2u;
    }
    if (!top_find(rec, len, number, &s, &n, &stag)) {
        if (!vlen)
            return (int)respell(rec, len, version);
        if (len + 8u + vlen > max)
            return -1;
        p = top_slot(rec, len, number);
        move_bytes(rec, p + 8u + vlen, p, len - p);
        put16(rec + p, number);
        put16(rec + p + 2u, 4u + vlen);
        put16(rec + p + 4u, tag);
        put16(rec + p + 6u, vlen);
        for (cut = 0; cut < vlen; cut++)
            rec[p + 8u + cut] = v[cut];
        return (int)respell(rec, len + 8u + vlen, version);
    }
    found = mt_tlv_find(rec + s, n, tag, &fat, &old);
    if (!found && !vlen)
        return (int)respell(rec, len, version);
    cut = found ? 4u + old : 0u;
    add = vlen ? 4u + vlen : 0u;
    if (len - cut + add > max || n - cut + add > 0xFFFFu)
        return -1;
    len = splice(rec, len, s + (found ? fat - 4u : fat), cut, tag, v, vlen);
    n = n - cut + add;
    if (n)
        put16(rec + s - 2u, n);
    else {                                                      /* the section is empty: it goes */
        move_bytes(rec, s - 4u, s, len - s);
        len -= 4u;
    }
    return (int)respell(rec, len, version);
}

int mt_rec_valid(const mt_u8 *rec, mt_u32 len, mt_u32 version)
{
    mt_u32 k = 0;

    if (version == 1u)
        return mt_tlv_valid(rec, len);
    if (version != 2u || !mt_tlv_valid(rec, len))
        return 0;
    while (k + 4u <= len) {
        mt_u32 n = be16(rec + k + 2u);
        if (!mt_tlv_valid(rec + k + 4u, n))
            return 0;
        k += 4u + n;
    }
    return 1;
}

static int fields_locked(const mt_u8 *rec, mt_u32 len, mt_u32 number, int (*known)(mt_u32, mt_u32))
{
    mt_u32 k = 0;

    while (k + 4u <= len) {
        mt_u32 t = be16(rec + k);
        if ((t & MT_TAG_MUST) && !known(number, t))
            return 1;
        k += 4u + be16(rec + k + 2u);
    }
    return 0;
}

int mt_rec_locked(const mt_u8 *rec, mt_u32 len, mt_u32 version, int (*known)(mt_u32 number, mt_u32 tag))
{
    mt_u32 k = 0;

    if (version == 1u)
        return fields_locked(rec, len, MT_SEC_WISHES, known);
    while (k + 4u <= len) {
        mt_u32 t = be16(rec + k), n = be16(rec + k + 2u), number = t & MT_TAG_NUMBER;
        if (known(number, 0u)) {
            if (fields_locked(rec + k + 4u, n, number, known))
                return 1;
        } else if (t & MT_TAG_MUST)
            return 1;                                           /* a section this reader must understand and does not */
        k += 4u + n;
    }
    return 0;
}
