/* Multitone's shared data, the kernel's part every member carries (the Multitone repository's spec/envelope.md,
 * spec/identity.md, spec/data-rule.md). Plain C, no library, no global state, no stock address: the caller gives
 * every buffer and every +Drive access. Wishes and stage 1's stock 1.12 (the reference member) build these same
 * files; a firmware author copies them as they are.
 *
 *   record.c   the item record: xxHash32, TLV fields, the 14-byte link (version 1 or 2), the envelope's sections
 *   stamp.c    the project stamp (the kernel's section 1: PID, MADE, LAST, USES), the +Drive stamps (MTWS), and
 *              the one question every check asks: is this project compatible with this firmware?
 *
 * Every multi-byte word is big-endian, at any alignment. */
#ifndef MTDATA_H
#define MTDATA_H

typedef unsigned int mt_u32;
typedef unsigned short mt_u16;
typedef unsigned char mt_u8;

/* -- the record (spec/envelope.md 2, 3) ------------------------------------------------------------------------ */

#define MT_REC_MAX 488u                 /* a whole record: one cell's room */
#define MT_TAG_MUST 0x8000u             /* a reader that does not know the field must not edit the record */
#define MT_TAG_MACHINE 0x4000u          /* the field means nothing once the sound's machine changes */
#define MT_TAG_NUMBER 0x3FFFu           /* an envelope's top-level tag: the firmware's number in these bits */
#define MT_SEC_KERNEL 1u                /* the kernel's section */
#define MT_SEC_WISHES 3u                /* a version 1 record is this section alone (Wishes' record, 2026-11-11) */
#define MT_LINK_BYTES 14u
#define MT_LINK_MAGIC 0x57u             /* 'W' */

mt_u32 mt_xxh32(const mt_u8 *p, mt_u32 n, mt_u32 seed);
void mt_hash(const mt_u8 *rec, mt_u32 len, mt_u32 *h0, mt_u32 *h1);

/* fields: tag u16, length u16, value; tags strictly ascending */
int mt_tlv_valid(const mt_u8 *rec, mt_u32 len);
int mt_tlv_find(const mt_u8 *rec, mt_u32 len, mt_u32 tag, mt_u32 *at, mt_u32 *vlen);
int mt_tlv_put(mt_u8 *rec, mt_u32 len, mt_u32 tag, const mt_u8 *v, mt_u32 vlen, mt_u32 max);

/* the link, 14 contiguous bytes: 'W', version, h0, h1, length, check */
struct mt_link {
    mt_u32 h0, h1;
    mt_u32 len;                         /* 1..MT_REC_MAX */
    mt_u32 version;                     /* 1: the record is section 3 alone; 2: an envelope */
};
int mt_link_decode(const mt_u8 *b, struct mt_link *k);          /* -> its version (1, 2), or 0: no link */
void mt_link_encode(mt_u8 *b, const struct mt_link *k);
mt_u32 mt_link_check(mt_u32 head, mt_u32 h0, mt_u32 h1, mt_u32 len);

/* A record as it is spelt: VERSION 1 (the bytes are section 3's fields) or 2 (an envelope). These find and edit one
 * firmware's section, and spell the result the way spec/envelope.md 3 says: version 1 whenever section 3 alone is
 * left, version 2 otherwise. They edit in place; MAX is the buffer's room (MT_REC_MAX for a cell's record). */
int mt_sec_find(const mt_u8 *rec, mt_u32 len, mt_u32 version, mt_u32 number, mt_u32 *at, mt_u32 *n);
int mt_field_find(const mt_u8 *rec, mt_u32 len, mt_u32 version, mt_u32 number, mt_u32 tag, mt_u32 *at,
                  mt_u32 *vlen);
int mt_field_put(mt_u8 *rec, mt_u32 len, mt_u32 *version, mt_u32 number, mt_u32 tag, const mt_u8 *v,
                 mt_u32 vlen, mt_u32 max);  /* -> the new length, or -1 (nothing changed) */
int mt_rec_valid(const mt_u8 *rec, mt_u32 len, mt_u32 version);
/* -> 1 when the record holds a MUST field or section this reader does not know: KNOWN(number, tag) says whether a
 * field of that firmware's section is known here (tag 0: the section itself) */
int mt_rec_locked(const mt_u8 *rec, mt_u32 len, mt_u32 version, int (*known)(mt_u32 number, mt_u32 tag));

/* -- identity (spec/identity.md 3) ----------------------------------------------------------------------------- */

#define MT_ID_BODY 40u                  /* number u16, flags u16, version u32, brand[16], name[16] */
#define MT_OPEN_ENTRY 48u               /* brand[16], name[16], min u32, max u32, 8 zero bytes */
#define MT_FW_MAGIC 0x4D544657u         /* 'MTFW' */

/* a firmware's own facts, from its MTFW descriptor (or, for stock 1.12, from the kernel) */
struct mt_self {
    const mt_u8 *id;                    /* its identity body, MT_ID_BODY bytes */
    const mt_u8 *opens;                 /* its open list: N entries of MT_OPEN_ENTRY bytes */
    mt_u32 n_opens;
    const mt_u8 *types_run;             /* 16 bytes: a bit per machine type it has an engine for */
    mt_u32 number;                      /* its own number (its section) */
};
int mt_desc_self(const mt_u8 *desc, mt_u32 bytes, struct mt_self *s);   /* an MTFW descriptor -> 0, or -1 */
int mt_opens(const struct mt_self *s, const mt_u8 *who);                 /* WHO (an identity body) in its list? */

/* -- the project stamp (spec/envelope.md 5) -------------------------------------------------------------------- */

#define MT_K_PID 0x0001u
#define MT_K_MADE 0x0002u
#define MT_K_LAST 0x0003u
#define MT_K_USES 0x0004u
#define MT_USES_MAX 32u                 /* section numbers in USES */

struct mt_uses {
    mt_u8 types[16];                    /* a bit per machine type the project's sounds use */
    mt_u16 sec[MT_USES_MAX];            /* section numbers found in the project, ascending; bit 15: a MUST one */
    mt_u32 n;
};
void mt_uses_clear(struct mt_uses *u);
void mt_uses_type(struct mt_uses *u, mt_u32 type);
void mt_uses_record(struct mt_uses *u, const mt_u8 *rec, mt_u32 len, mt_u32 version);
/* the kernel's section brought up to date in a project settings' record: PID and MADE if missing (PID from SEED),
 * LAST = ME, USES = U. Writes only what changed. -> the new length (LEN when nothing changed), or -1 */
int mt_stamp(mt_u8 *rec, mt_u32 len, mt_u32 *version, mt_u32 max, const mt_u8 *me, const struct mt_uses *u,
             const mt_u8 *seed8);

/* the verdict of spec/data-rule.md 5.1 */
#define MT_OK 0                         /* compatible (also: no stamp at all) */
#define MT_NOT_LISTED 1                 /* LAST is outside this firmware's open list */
#define MT_MUST 2                       /* a MUST section of a firmware this one does not know */
#define MT_TYPES 3                      /* machine types this firmware runs no engine for */
int mt_compatible(const struct mt_self *s, const mt_u8 *ksec, mt_u32 klen, mt_u8 *last_out);

/* -- the +Drive stamps, format MTWS (spec/envelope.md 6) ------------------------------------------------------- */

#define MT_STAMP_WS 0x4D8001u           /* the working project */
#define MT_STAMP_SLOT(n) (0x4D8002u + (n))   /* project slot n, 0..128 */
#define MT_STAMP_MAGIC 0x4D545753u      /* 'MTWS' */
int mt_stamp_sector(mt_u8 *sec, mt_u32 tie, const mt_u8 *ksec, mt_u32 klen);           /* -> 0, or -1 */
int mt_stamp_read(const mt_u8 *sec, mt_u32 tie, const mt_u8 **ksec, mt_u32 *klen);     /* -> 1 valid, 0 not */
mt_u32 mt_crc32(const mt_u8 *p, mt_u32 n);

#endif
