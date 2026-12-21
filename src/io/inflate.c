/*
 * inflate.c - DEFLATE decoder (see inflate.h), after RFC 1951.  Bits
 * come from the low end of each byte.  A block is stored, or coded with
 * two Huffman codes (literals and lengths; distances): the fixed ones,
 * or ones the block gives as code lengths.  A code is kept as the count
 * of codes of each length and the symbols in code order, and decoded a
 * bit at a time: small tables, no speed tricks.
 */
#include "io/inflate.h"

#define MAXBITS 15
#define MAXL    288             /* literal and length codes */
#define MAXD    30              /* distance codes */

typedef struct {
    const ed_u8 *in;
    size_t       n, pos;
    ed_u32       bits;          /* not yet used, low bit first */
    int          nbits;
    ed_u8       *out;
    size_t       cap, len;
    int          bad;
} inf;

typedef struct {
    short count[MAXBITS + 1];   /* codes of each length */
    short symbol[MAXL];         /* in code order */
} huff;

static int bits(inf *s, int need)
{
    int v;

    while (s->nbits < need) {
        if (s->pos >= s->n) {
            s->bad = 1;
            return 0;
        }
        s->bits |= (ed_u32)s->in[s->pos++] << s->nbits;
        s->nbits += 8;
    }
    v = (int)(s->bits & ((1UL << need) - 1));
    s->bits >>= need;
    s->nbits -= need;
    return v;
}

/* The code from n code lengths.  0: complete; above 0: codes left
   unused; below 0: more codes than a length has room for. */
static int build(huff *h, const short *len, int n)
{
    short offs[MAXBITS + 1];
    int i, left = 1;

    for (i = 0; i <= MAXBITS; i++)
        h->count[i] = 0;
    for (i = 0; i < n; i++)
        h->count[len[i]]++;
    if (h->count[0] == n)
        return 0;
    for (i = 1; i <= MAXBITS; i++) {
        left <<= 1;
        left -= h->count[i];
        if (left < 0)
            return left;
    }
    offs[1] = 0;
    for (i = 1; i < MAXBITS; i++)
        offs[i + 1] = (short)(offs[i] + h->count[i]);
    for (i = 0; i < n; i++)
        if (len[i] != 0)
            h->symbol[offs[len[i]]++] = (short)i;
    return left;
}

/* One symbol.  The codes of a length are a run of numbers; first is
   that run's first code, index its first symbol. */
static int decode(inf *s, const huff *h)
{
    int code = 0, first = 0, index = 0, len, count;

    for (len = 1; len <= MAXBITS; len++) {
        code |= bits(s, 1);
        if (s->bad)
            return -1;
        count = h->count[len];
        if (code - count < first)
            return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    s->bad = 1;
    return -1;
}

static void coded(inf *s, const huff *lc, const huff *dc)
{
    static const short lbase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43,
        51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const short lext[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4,
        4, 4, 5, 5, 5, 5, 0 };
    static const short dbase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257,
        385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289,
        16385, 24577 };
    static const short dext[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9,
        10, 10, 11, 11, 12, 12, 13, 13 };
    int sym, len;
    long dist;

    for (;;) {
        sym = decode(s, lc);
        if (s->bad)
            return;
        if (sym < 256) {
            if (s->len >= s->cap) {
                s->bad = 1;
                return;
            }
            s->out[s->len++] = (ed_u8)sym;
            continue;
        }
        if (sym == 256)
            return;
        sym -= 257;
        if (sym >= 29) {
            s->bad = 1;
            return;
        }
        len = lbase[sym] + bits(s, lext[sym]);
        sym = decode(s, dc);
        if (s->bad || sym >= 30) {
            s->bad = 1;
            return;
        }
        dist = (long)dbase[sym] + bits(s, dext[sym]);
        if (s->bad || (size_t)dist > s->len || s->len + (size_t)len > s->cap) {
            s->bad = 1;
            return;
        }
        while (len-- > 0) {             /* may run into itself */
            s->out[s->len] = s->out[s->len - (size_t)dist];
            s->len++;
        }
    }
}

static void stored(inf *s)
{
    unsigned len, nlen;

    s->bits = 0;                        /* to the next whole byte */
    s->nbits = 0;
    if (s->pos + 4 > s->n) {
        s->bad = 1;
        return;
    }
    len = (unsigned)s->in[s->pos] | ((unsigned)s->in[s->pos + 1] << 8);
    nlen = (unsigned)s->in[s->pos + 2] | ((unsigned)s->in[s->pos + 3] << 8);
    s->pos += 4;
    if (len != (~nlen & 0xFFFFu) || s->pos + len > s->n ||
        s->len + len > s->cap) {
        s->bad = 1;
        return;
    }
    while (len-- > 0)
        s->out[s->len++] = s->in[s->pos++];
}

static void fixed(inf *s)
{
    huff lc, dc;
    short len[MAXL];
    int i;

    for (i = 0; i < 144; i++)
        len[i] = 8;
    for (; i < 256; i++)
        len[i] = 9;
    for (; i < 280; i++)
        len[i] = 7;
    for (; i < MAXL; i++)
        len[i] = 8;
    build(&lc, len, MAXL);
    for (i = 0; i < MAXD; i++)
        len[i] = 5;
    build(&dc, len, MAXD);
    coded(s, &lc, &dc);
}

static void dynamic(inf *s)
{
    static const short order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    huff lc, dc;
    short len[MAXL + MAXD];
    int nl, nd, nc, i, sym, rep, prev, e;

    nl = bits(s, 5) + 257;
    nd = bits(s, 5) + 1;
    nc = bits(s, 4) + 4;
    if (s->bad || nl > MAXL || nd > MAXD) {
        s->bad = 1;
        return;
    }
    for (i = 0; i < nc; i++)
        len[order[i]] = (short)bits(s, 3);
    for (; i < 19; i++)
        len[order[i]] = 0;
    if (s->bad || build(&lc, len, 19) != 0) {   /* the code of the lengths */
        s->bad = 1;
        return;
    }
    for (i = 0; i < nl + nd;) {
        sym = decode(s, &lc);
        if (s->bad)
            return;
        if (sym < 16) {
            len[i++] = (short)sym;
            continue;
        }
        prev = 0;
        if (sym == 16) {
            if (i == 0) {
                s->bad = 1;
                return;
            }
            prev = len[i - 1];
            rep = 3 + bits(s, 2);
        } else if (sym == 17) {
            rep = 3 + bits(s, 3);
        } else {
            rep = 11 + bits(s, 7);
        }
        if (s->bad || i + rep > nl + nd) {
            s->bad = 1;
            return;
        }
        while (rep-- > 0)
            len[i++] = (short)prev;
    }
    if (len[256] == 0) {                /* no end of block */
        s->bad = 1;
        return;
    }
    /* a code with one symbol is not complete, and is allowed */
    e = build(&lc, len, nl);
    if (e < 0 || (e > 0 && nl - lc.count[0] != 1)) {
        s->bad = 1;
        return;
    }
    e = build(&dc, len + nl, nd);
    if (e < 0 || (e > 0 && nd - dc.count[0] != 1)) {
        s->bad = 1;
        return;
    }
    coded(s, &lc, &dc);
}

long ed_inflate(const ed_u8 *src, size_t n, ed_u8 *dst, size_t cap)
{
    inf s;
    int last, type;

    s.in = src;
    s.n = n;
    s.pos = 0;
    s.bits = 0;
    s.nbits = 0;
    s.out = dst;
    s.cap = cap;
    s.len = 0;
    s.bad = 0;
    do {
        last = bits(&s, 1);
        type = bits(&s, 2);
        if (s.bad)
            break;
        if (type == 0)
            stored(&s);
        else if (type == 1)
            fixed(&s);
        else if (type == 2)
            dynamic(&s);
        else
            s.bad = 1;
    } while (!last && !s.bad);
    return s.bad ? -1 : (long)s.len;
}
