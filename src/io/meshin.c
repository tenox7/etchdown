/*
 * meshin.c - OBJ and 3MF import (see meshin.h).
 *
 * OBJ: "v x y z" and "f a b c ..." lines; a corner is "v", "v/vt",
 * "v//vn" or "v/vt/vn", counted from 1, or from the end when negative.
 * A face of more than 3 corners is cut by ears (it may be concave).
 *
 * 3MF: a ZIP package.  _rels/.rels names the model part (else
 * 3D/3dmodel.model).  In it <object id> holds a <mesh> (<vertex x y z>,
 * <triangle v1 v2 v3>) or <component objectid transform [path]>s, and
 * <build> has <item objectid transform [path]>s.  A transform is 12
 * numbers, a 4 x 3 matrix for row vectors.  path (the production
 * extension) names another model part of the package.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "io/stlin.h"
#include "io/zip.h"
#include "io/meshin.h"

#define BIG   1e15              /* mm: past this, not a number to use */
#define DEPTH 16                /* components in components */
#define PARTS 256               /* model parts of one package */
#define EARS  1024              /* corners of a face cut by ears: more go
                                   as a fan (ears take n x n x n steps) */
#define MOST  4000000L          /* triangles of one 3MF: a small file
                                   can name one object very often */

typedef struct {
    double *t;
    long    n, cap;
} tbuf;

static void tri_add(tbuf *b, const double *p, const double *q,
                    const double *r)
{
    double *t;
    int i;

    for (i = 0; i < 3; i++)
        if (p[i] != p[i] || p[i] > BIG || p[i] < -BIG || q[i] != q[i] ||
            q[i] > BIG || q[i] < -BIG || r[i] != r[i] || r[i] > BIG ||
            r[i] < -BIG)
            return;
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 256;
        b->t = (double *)ed_realloc(b->t, (size_t)b->cap * 9 *
                                    sizeof(double));
    }
    t = b->t + b->n * 9;
    memcpy(t, p, 3 * sizeof(double));
    memcpy(t + 3, q, 3 * sizeof(double));
    memcpy(t + 6, r, 3 * sizeof(double));
    b->n++;
}

static long tri_done(tbuf *b, double **tri)
{
    if (b->t == NULL)
        b->t = (double *)ed_malloc(9 * sizeof(double));
    *tri = b->t;
    return b->n;
}

/* strtod; "nan" and "inf" read as too big to use (see stlin.c) */
static double num(const char *w, char **end)
{
    const char *q = w + (*w == '-' || *w == '+');

    if (ed_strcasecmp(q, "nan") == 0 || ed_strcasecmp(q, "inf") == 0 ||
        ed_strcasecmp(q, "infinity") == 0) {
        *end = (char *)w + strlen(w);
        return 2.0 * BIG;
    }
    return strtod(w, end);
}

/* ---- OBJ ------------------------------------------------------------ */

/* the next word of the line at *pp; 0 at the line's end */
static int lword(const char **pp, const char *end, char *w, size_t wsz)
{
    const char *p = *pp;
    size_t n = 0;

    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r'))
        p++;
    if (p >= end || *p == '\n') {
        *pp = p;
        return 0;
    }
    while (p < end && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (n + 1 < wsz)
            w[n++] = *p;
        p++;
    }
    w[n] = '\0';
    *pp = p;
    return 1;
}

static void sub3(const double *a, const double *b, double *r)
{
    r[0] = a[0] - b[0];
    r[1] = a[1] - b[1];
    r[2] = a[2] - b[2];
}

/* (b - a) x (c - b) . n: above 0 where a b c turn as the polygon */
static double turn(const double *a, const double *b, const double *c,
                   const double *n)
{
    double u[3], v[3];

    sub3(b, a, u);
    sub3(c, b, v);
    return (u[1] * v[2] - u[2] * v[1]) * n[0] +
           (u[2] * v[0] - u[0] * v[2]) * n[1] +
           (u[0] * v[1] - u[1] * v[0]) * n[2];
}

static int same3(const double *a, const double *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

/* The polygon ix[0..n-1] (points of v, 3 numbers each) as triangles:
   ears cut off one by one; what no ear is found for goes as a fan.  ix
   is used up. */
static void polygon(tbuf *out, const double *v, long *ix, int n)
{
    double nrm[3];
    const double *a, *b, *c, *p;
    long guard = (long)n * n;
    int i, j, k, ear;

    nrm[0] = nrm[1] = nrm[2] = 0.0;
    for (i = 0; i < n; i++) {           /* Newell: the polygon's normal */
        a = v + 3 * ix[i];
        b = v + 3 * ix[(i + 1) % n];
        nrm[0] += (a[1] - b[1]) * (a[2] + b[2]);
        nrm[1] += (a[2] - b[2]) * (a[0] + b[0]);
        nrm[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    while (n > 3 && n <= EARS && guard-- > 0) {
        ear = -1;
        for (i = 0; i < n && ear < 0; i++) {
            a = v + 3 * ix[(i + n - 1) % n];
            b = v + 3 * ix[i];
            c = v + 3 * ix[(i + 1) % n];
            if (turn(a, b, c, nrm) <= 0.0)
                continue;               /* a notch, or no corner */
            for (j = 0; j < n; j++) {
                p = v + 3 * ix[j];
                if (same3(p, a) || same3(p, b) || same3(p, c))
                    continue;
                if (turn(a, b, p, nrm) >= 0.0 &&
                    turn(b, c, p, nrm) >= 0.0 && turn(c, a, p, nrm) >= 0.0)
                    break;              /* a point in the ear */
            }
            if (j == n)
                ear = i;
        }
        if (ear < 0)
            break;
        tri_add(out, v + 3 * ix[(ear + n - 1) % n], v + 3 * ix[ear],
                v + 3 * ix[(ear + 1) % n]);
        for (k = ear; k + 1 < n; k++)
            ix[k] = ix[k + 1];
        n--;
    }
    for (i = 1; i + 1 < n; i++)
        tri_add(out, v + 3 * ix[0], v + 3 * ix[i], v + 3 * ix[i + 1]);
}

long ed_obj_parse(const char *data, size_t len, double mm, int yup,
                  double **tri, char *err, size_t esz)
{
    const char *p = data, *end = data + len;
    char w[64], *e;
    double *v = NULL, q[3];
    long nv = 0, capv = 0, *ix = NULL, k;
    int capix = 0, n, j;
    tbuf out;

    *tri = NULL;
    err[0] = '\0';
    out.t = NULL;
    out.n = out.cap = 0;
    while (p < end) {
        if (!lword(&p, end, w, sizeof w)) {
            if (p < end)
                p++;                    /* an empty line */
            continue;
        }
        if (strcmp(w, "v") == 0) {
            for (j = 0; j < 3; j++) {
                if (!lword(&p, end, w, sizeof w)) {
                    ed_snprintf(err, esz, "a vertex without 3 numbers");
                    goto bad;
                }
                q[j] = num(w, &e) * mm;
                if (e == w || *e != '\0') {
                    ed_snprintf(err, esz, "\"%s\" is not a number", w);
                    goto bad;
                }
            }
            if (nv == capv) {
                capv = capv ? capv * 2 : 256;
                v = (double *)ed_realloc(v, (size_t)capv * 3 *
                                         sizeof(double));
            }
            v[3 * nv] = q[0];
            v[3 * nv + 1] = yup ? -q[2] : q[1];
            v[3 * nv + 2] = yup ? q[1] : q[2];
            nv++;
        } else if (strcmp(w, "f") == 0) {
            n = 0;
            while (lword(&p, end, w, sizeof w)) {
                k = strtol(w, &e, 10);
                if (e == w || (*e != '\0' && *e != '/')) {
                    ed_snprintf(err, esz, "\"%s\" is not a face's corner",
                                w);
                    goto bad;
                }
                k = k < 0 ? nv + k : k - 1;
                if (k < 0 || k >= nv) {
                    ed_snprintf(err, esz, "a face names vertex %s; there "
                                "are %ld", w, nv);
                    goto bad;
                }
                if (n == capix) {
                    capix = capix ? capix * 2 : 64;
                    ix = (long *)ed_realloc(ix, (size_t)capix *
                                            sizeof(long));
                }
                ix[n++] = k;
            }
            if (n == 3)
                tri_add(&out, v + 3 * ix[0], v + 3 * ix[1], v + 3 * ix[2]);
            else if (n > 3)
                polygon(&out, v, ix, n);
        }
        while (p < end && *p != '\n')   /* the rest of the line */
            p++;
    }
    ed_free(v);
    ed_free(ix);
    if (nv == 0) {
        ed_free(out.t);
        ed_snprintf(err, esz, "not an OBJ file: no vertex in it");
        return -1;
    }
    return tri_done(&out, tri);
bad:
    ed_free(v);
    ed_free(ix);
    ed_free(out.t);
    return -1;
}

/* ---- XML, as much as 3MF needs --------------------------------------- */

/* The next tag at or after *pp: 1 a start tag (or an empty one), 2 an
   end tag, 0 none left.  Its name without a prefix into nm; a start
   tag's attributes are a0 .. a1.  Comments and the like are passed. */
static int xtag(const char **pp, const char *end, char *nm, size_t nsz,
                const char **a0, const char **a1)
{
    const char *p = *pp, *s;
    size_t n;
    int endtag, q;

    for (;;) {
        while (p < end && *p != '<')
            p++;
        if (end - p < 2)
            return 0;
        if (end - p >= 4 && strncmp(p, "<!--", 4) == 0) {
            for (p += 4; end - p >= 3 && strncmp(p, "-->", 3) != 0; p++)
                ;
            continue;
        }
        if (end - p >= 9 && strncmp(p, "<![CDATA[", 9) == 0) {
            for (p += 9; end - p >= 3 && strncmp(p, "]]>", 3) != 0; p++)
                ;
            continue;
        }
        if (p[1] == '?' || p[1] == '!') {
            while (p < end && *p != '>')
                p++;
            continue;
        }
        break;
    }
    p++;
    endtag = *p == '/';
    if (endtag)
        p++;
    s = p;
    while (p < end && *p != ' ' && *p != '\t' && *p != '\r' &&
           *p != '\n' && *p != '/' && *p != '>') {
        if (*p == ':')
            s = p + 1;
        p++;
    }
    n = (size_t)(p - s) < nsz - 1 ? (size_t)(p - s) : nsz - 1;
    memcpy(nm, s, n);
    nm[n] = '\0';
    *a0 = p;
    for (q = 0; p < end && (q || *p != '>'); p++) {
        if (q && *p == q)
            q = 0;
        else if (!q && (*p == '"' || *p == '\''))
            q = *p;
    }
    *a1 = p;
    *pp = p < end ? p + 1 : p;
    return endtag ? 2 : 1;
}

/* Attribute `name` (a prefix before it does not count) of a0 .. a1 into
   val; 0 if the tag has none. */
static int xattr(const char *a0, const char *a1, const char *name,
                 char *val, size_t vsz)
{
    const char *p = a0, *s, *e;
    size_t nl = strlen(name), n;
    int q, hit;

    while (p < a1) {
        while (p < a1 && (*p == ' ' || *p == '\t' || *p == '\r' ||
                          *p == '\n' || *p == '/'))
            p++;
        s = p;
        while (p < a1 && *p != '=' && *p != ' ' && *p != '\t' &&
               *p != '\r' && *p != '\n') {
            if (*p == ':')
                s = p + 1;
            p++;
        }
        hit = (size_t)(p - s) == nl && strncmp(s, name, nl) == 0;
        while (p < a1 && *p != '=')
            p++;
        if (p >= a1)
            return 0;
        p++;
        while (p < a1 && (*p == ' ' || *p == '\t' || *p == '\r' ||
                          *p == '\n'))
            p++;
        if (p >= a1 || (*p != '"' && *p != '\''))
            return 0;
        q = *p++;
        e = p;
        while (e < a1 && *e != q)
            e++;
        if (hit) {
            n = (size_t)(e - p) < vsz - 1 ? (size_t)(e - p) : vsz - 1;
            memcpy(val, p, n);
            val[n] = '\0';
            return 1;
        }
        p = e < a1 ? e + 1 : e;
    }
    return 0;
}

/* ---- 3MF ------------------------------------------------------------ */

typedef struct {
    int  part;                  /* the model part it is in */
    long id;
    long v0, nv, t0, nt;        /* its mesh, in m3.v and m3.t */
    long c0, nc;                /* its components, in m3.c */
} mobj;

/* an object in use: a component, or a build item */
typedef struct {
    int    part;
    long   id;
    double m[12];
} mref;

typedef struct {
    const char *zip;
    size_t      zn;
    char       *path[PARTS];    /* the model parts; [0] the first */
    int         npath;
    double     *v;
    long        nv, capv;
    long       *t;
    long        nt, capt;
    mobj       *o;
    long        no, capo;
    mref       *c;
    long        nc, capc;
    mref       *item;
    long        ni, capi;
    double      unit;           /* mm */
    tbuf        out;
    long        uses;           /* objects put out so far */
} m3;

static int part_of(m3 *m, const char *path, int here)
{
    int i;

    if (path == NULL || path[0] == '\0')
        return here;
    for (i = 0; i < m->npath; i++)
        if (ed_strcasecmp(m->path[i] + (m->path[i][0] == '/'),
                          path + (path[0] == '/')) == 0)
            return i;
    if (m->npath >= PARTS)
        return here;
    m->path[m->npath] = (char *)ed_malloc(strlen(path) + 1);
    strcpy(m->path[m->npath], path);
    return m->npath++;
}

static void ident(double *m)
{
    int i;

    for (i = 0; i < 12; i++)
        m[i] = i % 4 == 0 && i < 9 ? 1.0 : 0.0;
}

static void use(m3 *m, int here, const char *a0, const char *a1, mref *r)
{
    char val[400], *p, *e;
    int i;

    r->id = xattr(a0, a1, "objectid", val, sizeof val) ? atol(val) : -1;
    r->part = part_of(m, xattr(a0, a1, "path", val, sizeof val) ? val : NULL,
                      here);
    ident(r->m);
    if (xattr(a0, a1, "transform", val, sizeof val)) {
        for (p = val, i = 0; i < 12; i++, p = e) {
            r->m[i] = strtod(p, &e);
            if (e == p)
                break;
        }
        if (i < 12)
            ident(r->m);
    }
}

static double unit_mm(const char *u)
{
    static const char *const nm[] = { "micron", "millimeter", "centimeter",
                                      "inch", "foot", "meter" };
    static const double mm[] = { 0.001, 1.0, 10.0, 25.4, 304.8, 1000.0 };
    int i;

    for (i = 0; i < 6; i++)
        if (ed_strcasecmp(u, nm[i]) == 0)
            return mm[i];
    return 1.0;
}

/* one model part's objects and uses */
static void part(m3 *m, int here, const char *data, size_t len)
{
    const char *p = data, *end = data + len, *a0, *a1;
    char nm[32], val[64], *e;
    mobj *cur = NULL;
    static const char *const xyz[3] = { "x", "y", "z" };
    static const char *const v123[3] = { "v1", "v2", "v3" };
    int k, i;

    while ((k = xtag(&p, end, nm, sizeof nm, &a0, &a1)) != 0) {
        if (k == 2) {
            if (strcmp(nm, "object") == 0)
                cur = NULL;
            continue;
        }
        if (strcmp(nm, "vertex") == 0 && cur != NULL) {
            if (m->nv == m->capv) {
                m->capv = m->capv ? m->capv * 2 : 1024;
                m->v = (double *)ed_realloc(m->v, (size_t)m->capv * 3 *
                                            sizeof(double));
            }
            for (i = 0; i < 3; i++)
                m->v[3 * m->nv + i] = xattr(a0, a1, xyz[i], val, sizeof val)
                                      ? num(val, &e) : 2.0 * BIG;
            m->nv++;
            cur->nv++;
        } else if (strcmp(nm, "triangle") == 0 && cur != NULL) {
            if (m->nt == m->capt) {
                m->capt = m->capt ? m->capt * 2 : 1024;
                m->t = (long *)ed_realloc(m->t, (size_t)m->capt * 3 *
                                          sizeof(long));
            }
            for (i = 0; i < 3; i++)
                m->t[3 * m->nt + i] = xattr(a0, a1, v123[i], val, sizeof val)
                                      ? atol(val) : -1;
            m->nt++;
            cur->nt++;
        } else if (strcmp(nm, "object") == 0) {
            if (m->no == m->capo) {
                m->capo = m->capo ? m->capo * 2 : 64;
                m->o = (mobj *)ed_realloc(m->o, (size_t)m->capo *
                                          sizeof(mobj));
            }
            cur = m->o + m->no++;
            cur->part = here;
            cur->id = xattr(a0, a1, "id", val, sizeof val) ? atol(val) : -1;
            cur->v0 = m->nv;
            cur->t0 = m->nt;
            cur->c0 = m->nc;
            cur->nv = cur->nt = cur->nc = 0;
        } else if (strcmp(nm, "component") == 0 && cur != NULL) {
            if (m->nc == m->capc) {
                m->capc = m->capc ? m->capc * 2 : 64;
                m->c = (mref *)ed_realloc(m->c, (size_t)m->capc *
                                          sizeof(mref));
            }
            use(m, here, a0, a1, m->c + m->nc++);
            cur->nc++;
        } else if (strcmp(nm, "item") == 0) {
            if (m->ni == m->capi) {
                m->capi = m->capi ? m->capi * 2 : 64;
                m->item = (mref *)ed_realloc(m->item, (size_t)m->capi *
                                             sizeof(mref));
            }
            use(m, here, a0, a1, m->item + m->ni++);
        } else if (strcmp(nm, "model") == 0 && here == 0) {
            if (xattr(a0, a1, "unit", val, sizeof val))
                m->unit = unit_mm(val);
        }
    }
}

/* p * A, then * B: the 4 x 3 matrix of both (row vectors) */
static void mmul(const double *a, const double *b, double *r)
{
    int i, j;

    for (i = 0; i < 4; i++)
        for (j = 0; j < 3; j++)
            r[3 * i + j] = a[3 * i] * b[j] + a[3 * i + 1] * b[3 + j] +
                           a[3 * i + 2] * b[6 + j] + (i == 3 ? b[9 + j]
                                                             : 0.0);
}

static void emit(m3 *m, const mref *r, const double *M, int depth)
{
    const mobj *o = NULL;
    const double *v;
    double q[9], C[12];
    long i, k;
    int j;

    for (i = 0; i < m->no && o == NULL; i++)
        if (m->o[i].part == r->part && m->o[i].id == r->id)
            o = m->o + i;
    if (o == NULL || depth > DEPTH || m->uses > MOST || m->out.n > MOST)
        return;
    m->uses++;
    for (i = 0; i < o->nt; i++) {
        for (j = 0; j < 3; j++) {
            k = m->t[3 * (o->t0 + i) + j];
            if (k < 0 || k >= o->nv)
                break;
            v = m->v + 3 * (o->v0 + k);
            q[3 * j] = (v[0] * M[0] + v[1] * M[3] + v[2] * M[6] + M[9]) *
                       m->unit;
            q[3 * j + 1] = (v[0] * M[1] + v[1] * M[4] + v[2] * M[7] +
                            M[10]) * m->unit;
            q[3 * j + 2] = (v[0] * M[2] + v[1] * M[5] + v[2] * M[8] +
                            M[11]) * m->unit;
        }
        if (j == 3)
            tri_add(&m->out, q, q + 3, q + 6);
    }
    for (i = 0; i < o->nc; i++) {
        mmul(m->c[o->c0 + i].m, M, C);
        emit(m, m->c + o->c0 + i, C, depth + 1);
    }
}

/* the model part _rels/.rels names, into buf; else the usual one */
static void first_part(const char *zip, size_t zn, char *buf, size_t bsz)
{
    const char *p, *end, *a0, *a1;
    char *rels, nm[32], val[300], err[80];
    size_t len, l;
    int i;

    ed_strlcpy(buf, "3D/3dmodel.model", bsz);
    if (ed_zip_get(zip, zn, "_rels/.rels", &rels, &len, err, sizeof err)) {
        p = rels;
        end = rels + len;
        while (xtag(&p, end, nm, sizeof nm, &a0, &a1) != 0) {
            if (strcmp(nm, "Relationship") != 0 ||
                !xattr(a0, a1, "Type", val, sizeof val))
                continue;
            l = strlen(val);
            if (l < 7 || ed_strcasecmp(val + l - 7, "3dmodel") != 0)
                continue;
            if (xattr(a0, a1, "Target", val, sizeof val))
                ed_strlcpy(buf, val, bsz);
            break;
        }
        ed_free(rels);
        return;
    }
    /* no .rels: a member that ends in .model */
    for (i = 0; ed_zip_name(zip, zn, i, val, sizeof val); i++) {
        l = strlen(val);
        if (l > 6 && ed_strcasecmp(val + l - 6, ".model") == 0) {
            ed_strlcpy(buf, val, bsz);
            return;
        }
    }
}

long ed_3mf_parse(const char *data, size_t len, double **tri, char *err,
                  size_t esz)
{
    m3 *m;
    mref all;
    double I[12];
    char name[300], *xml;
    size_t xl;
    long i, n = -1;
    int k;

    *tri = NULL;
    err[0] = '\0';
    m = (m3 *)ed_malloc(sizeof *m);
    memset(m, 0, sizeof *m);
    m->zip = data;
    m->zn = len;
    m->unit = 1.0;
    first_part(data, len, name, sizeof name);
    part_of(m, name, 0);
    for (k = 0; k < m->npath; k++) {
        if (!ed_zip_get(data, len, m->path[k], &xml, &xl, err, esz))
            goto done;
        part(m, k, xml, xl);
        ed_free(xml);
    }
    ident(I);
    if (m->ni > 0) {
        for (i = 0; i < m->ni; i++)
            emit(m, m->item + i, m->item[i].m, 0);
    } else {                    /* no build: every object with a mesh */
        ident(all.m);
        for (i = 0; i < m->no; i++) {
            all.part = m->o[i].part;
            all.id = m->o[i].id;
            if (m->o[i].nt > 0)
                emit(m, &all, I, 0);
        }
    }
    if (m->uses > MOST || m->out.n > MOST) {
        ed_snprintf(err, esz, "more than %ld triangles", MOST);
        goto done;
    }
    n = tri_done(&m->out, tri);
done:
    if (n < 0)
        ed_free(m->out.t);
    for (k = 0; k < m->npath; k++)
        ed_free(m->path[k]);
    ed_free(m->v);
    ed_free(m->t);
    ed_free(m->o);
    ed_free(m->c);
    ed_free(m->item);
    ed_free(m);
    return n;
}

/* ---- any of the three ------------------------------------------------ */

int ed_mesh_kind(const char *data, size_t len, const char *path)
{
    size_t l = path != NULL ? strlen(path) : 0;

    if (len >= 4 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 &&
        data[3] == 4)
        return ED_MK_3MF;
    if (l >= 4 && ed_strcasecmp(path + l - 4, ".obj") == 0)
        return ED_MK_OBJ;
    if (l >= 4 && ed_strcasecmp(path + l - 4, ".3mf") == 0)
        return ED_MK_3MF;
    return ED_MK_STL;
}

long ed_mesh_parse(const char *data, size_t len, const char *path,
                   double obj_mm, int obj_yup, double **tri, char *err,
                   size_t esz)
{
    switch (ed_mesh_kind(data, len, path)) {
    case ED_MK_3MF:
        return ed_3mf_parse(data, len, tri, err, esz);
    case ED_MK_OBJ:
        return ed_obj_parse(data, len, obj_mm, obj_yup, tri, err, esz);
    default:
        return ed_stl_parse(data, len, tri, err, esz);
    }
}
