/*
 * zip.c - a ZIP writer, store only (PKWARE APPNOTE 4.3.7, 4.3.12,
 * 4.3.16): local header and data per file, then the central directory
 * and the end record.  Little-endian on every host.
 */
#include <string.h>
#include "io/zip.h"
#include "io/inflate.h"

#define DOS_DATE 0x0021         /* 1980-01-01 */
#define DOS_TIME 0x0000
#define VERSION  20             /* 2.0 */

static ed_u32 table[256];
static int have_table;

ed_u32 ed_crc32(const void *p, size_t n)
{
    const ed_u8 *b = (const ed_u8 *)p;
    ed_u32 c;
    int i, k;

    if (!have_table) {
        for (i = 0; i < 256; i++) {
            c = (ed_u32)i;
            for (k = 0; k < 8; k++)
                c = (c & 1) ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        have_table = 1;
    }
    c = 0xFFFFFFFFUL;
    while (n-- > 0)
        c = table[(c ^ *b++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}

static void u16(ed_sbuf *b, unsigned v)
{
    ed_u8 t[2];

    ed_put_u16le(t, (ed_u16)v);
    ed_sb_mem(b, t, 2);
}

static void u32(ed_sbuf *b, ed_u32 v)
{
    ed_u8 t[4];

    ed_put_u32le(t, v);
    ed_sb_mem(b, t, 4);
}

void ed_zip_begin(ed_zip *z, ed_sbuf *out)
{
    z->out = out;
    ed_sb_init(&z->cd);
    z->n = 0;
}

void ed_zip_add(ed_zip *z, const char *name, const void *data, size_t n)
{
    ed_u32 crc = ed_crc32(data, n), at = (ed_u32)z->out->n;
    size_t ln = strlen(name);

    /* local file header */
    u32(z->out, 0x04034B50UL);
    u16(z->out, VERSION);
    u16(z->out, 0);                     /* flags */
    u16(z->out, 0);                     /* stored */
    u16(z->out, DOS_TIME);
    u16(z->out, DOS_DATE);
    u32(z->out, crc);
    u32(z->out, (ed_u32)n);
    u32(z->out, (ed_u32)n);
    u16(z->out, (unsigned)ln);
    u16(z->out, 0);                     /* no extra field */
    ed_sb_mem(z->out, name, ln);
    ed_sb_mem(z->out, data, n);
    /* its central directory entry */
    u32(&z->cd, 0x02014B50UL);
    u16(&z->cd, VERSION);               /* made by: MS-DOS, 2.0 */
    u16(&z->cd, VERSION);
    u16(&z->cd, 0);
    u16(&z->cd, 0);
    u16(&z->cd, DOS_TIME);
    u16(&z->cd, DOS_DATE);
    u32(&z->cd, crc);
    u32(&z->cd, (ed_u32)n);
    u32(&z->cd, (ed_u32)n);
    u16(&z->cd, (unsigned)ln);
    u16(&z->cd, 0);                     /* extra */
    u16(&z->cd, 0);                     /* comment */
    u16(&z->cd, 0);                     /* disk */
    u16(&z->cd, 0);                     /* internal attributes */
    u32(&z->cd, 0);                     /* external attributes */
    u32(&z->cd, at);
    ed_sb_mem(&z->cd, name, ln);
    z->n++;
}

void ed_zip_end(ed_zip *z)
{
    ed_u32 at = (ed_u32)z->out->n;

    ed_sb_mem(z->out, z->cd.s, z->cd.n);
    u32(z->out, 0x06054B50UL);
    u16(z->out, 0);                     /* this disk */
    u16(z->out, 0);                     /* the directory's disk */
    u16(z->out, (unsigned)z->n);
    u16(z->out, (unsigned)z->n);
    u32(z->out, (ed_u32)z->cd.n);
    u32(z->out, at);
    u16(z->out, 0);                     /* no comment */
    ed_sb_free(&z->cd);
}

/* ---- reading -------------------------------------------------------- */

#define SIG_END   0x06054b50UL
#define SIG_CDIR  0x02014b50UL
#define SIG_LOCAL 0x04034b50UL
#define BIGGEST   0x40000000UL  /* a member of 1 GB: no model is that */

/* The central directory: its first entry's offset and the entry count;
   0 if z is no ZIP archive. */
static int cdir(const ed_u8 *z, size_t n, size_t *off, int *count)
{
    size_t e, lo;

    if (n < 22)
        return 0;
    lo = n > 22 + 65535 ? n - 22 - 65535 : 0;   /* a comment may follow */
    for (e = n - 22;; e--) {
        if (ed_get_u32le(z + e) == SIG_END)
            break;
        if (e == lo)
            return 0;
    }
    *count = (int)ed_get_u16le(z + e + 10);
    *off = (size_t)ed_get_u32le(z + e + 16);
    return *off <= e;
}

/* Entry at *off: its name (not ended) and length; *off to the next. */
static const ed_u8 *entry(const ed_u8 *z, size_t n, size_t *off,
                          const char **name, size_t *nl)
{
    const ed_u8 *p = z + *off;
    size_t el, cl;

    if (*off + 46 > n || ed_get_u32le(p) != SIG_CDIR)
        return NULL;
    *nl = ed_get_u16le(p + 28);
    el = ed_get_u16le(p + 30);
    cl = ed_get_u16le(p + 32);
    if (*off + 46 + *nl + el + cl > n)
        return NULL;
    *name = (const char *)p + 46;
    *off += 46 + *nl + el + cl;
    return p;
}

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same_name(const char *a, size_t al, const char *b)
{
    size_t i, bl;

    if (al > 0 && a[0] == '/') {
        a++;
        al--;
    }
    if (b[0] == '/')
        b++;
    bl = strlen(b);
    if (al != bl)
        return 0;
    for (i = 0; i < al; i++)
        if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
            return 0;
    return 1;
}

int ed_zip_name(const void *zip, size_t n, int i, char *buf, size_t bsz)
{
    const ed_u8 *z = (const ed_u8 *)zip;
    const char *nm;
    size_t off, nl;
    int count, k;

    if (!cdir(z, n, &off, &count) || i < 0 || i >= count || bsz == 0)
        return 0;
    for (k = 0; k <= i; k++)
        if (entry(z, n, &off, &nm, &nl) == NULL)
            return 0;
    if (nl >= bsz)
        nl = bsz - 1;
    memcpy(buf, nm, nl);
    buf[nl] = '\0';
    return 1;
}

int ed_zip_get(const void *zip, size_t n, const char *name, char **out,
               size_t *len, char *err, size_t esz)
{
    const ed_u8 *z = (const ed_u8 *)zip, *p = NULL, *d;
    const char *nm;
    size_t off, nl, at, csz, usz;
    int count, k, method;
    long got;
    char *o;

    *out = NULL;
    *len = 0;
    err[0] = '\0';
    if (!cdir(z, n, &off, &count)) {
        ed_snprintf(err, esz, "not a ZIP archive");
        return 0;
    }
    for (k = 0; k < count; k++) {
        p = entry(z, n, &off, &nm, &nl);
        if (p == NULL) {
            ed_snprintf(err, esz, "the ZIP archive is damaged");
            return 0;
        }
        if (same_name(nm, nl, name))
            break;
    }
    if (k == count) {
        ed_snprintf(err, esz, "no %s in the archive", name);
        return 0;
    }
    method = (int)ed_get_u16le(p + 10);
    csz = (size_t)ed_get_u32le(p + 20);
    usz = (size_t)ed_get_u32le(p + 24);
    at = (size_t)ed_get_u32le(p + 42);
    if (at + 30 > n || ed_get_u32le(z + at) != SIG_LOCAL) {
        ed_snprintf(err, esz, "the ZIP archive is damaged");
        return 0;
    }
    at += 30 + ed_get_u16le(z + at + 26) + ed_get_u16le(z + at + 28);
    /* deflate makes at most 1032 bytes of one */
    if (at > n || csz > n - at || usz > BIGGEST ||
        (method == 0 && usz != csz) || usz / 1100 > csz + 1) {
        ed_snprintf(err, esz, "the ZIP archive is damaged");
        return 0;
    }
    if (method != 0 && method != 8) {
        ed_snprintf(err, esz, "%s is packed in a way EtchDown does not "
                    "know (method %d)", name, method);
        return 0;
    }
    d = z + at;
    o = (char *)ed_malloc(usz + 1);
    if (method == 0) {
        memcpy(o, d, usz);
        got = (long)usz;
    } else {
        got = ed_inflate(d, csz, (ed_u8 *)o, usz);
    }
    if (got != (long)usz || ed_crc32(o, usz) != ed_get_u32le(p + 16)) {
        ed_free(o);
        ed_snprintf(err, esz, "%s in the archive is damaged", name);
        return 0;
    }
    o[usz] = '\0';
    *out = o;
    *len = usz;
    return 1;
}
