/*
 * dump.c - a canonical text dump of an entity set (PLAN Phase 2).
 *
 * Vertices are listed in coordinate order and everything else by vertex
 * index, so two sets with the same geometry dump the same whatever
 * their handles or the order they were built in.  Coordinates are
 * printed to 1 nm.  Not a file format: Phase 4 builds .etd on it.
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

static ed_eset *sort_s;         /* qsort has no context argument */

static int vcmp(const void *pa, const void *pb)
{
    ed_v3 a = ED_GVP(sort_s, *(const ed_h *)pa)->p;
    ed_v3 b = ED_GVP(sort_s, *(const ed_h *)pb)->p;

    if (a.x != b.x)
        return a.x < b.x ? -1 : 1;
    if (a.y != b.y)
        return a.y < b.y ? -1 : 1;
    if (a.z != b.z)
        return a.z < b.z ? -1 : 1;
    return 0;
}

static int scmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static double clean(double x)
{
    return fabs(x) < 5e-7 ? 0.0 : x;
}

/* A loop as vertex indices, started at its smallest. */
static void loopstr(ed_eset *s, ed_h l, const int *idx, ed_sbuf *b)
{
    ed_h c0 = GL(l)->c, c, best;
    int k, n = ed_g_llen(s, l);

    best = c = c0;
    do {
        if (idx[ed_g_cfrom(s, c)] < idx[ed_g_cfrom(s, best)])
            best = c;
        c = GC(c)->n;
    } while (c != c0);
    for (k = 0, c = best; k < n; k++, c = GC(c)->n)
        ed_sb_printf(b, " %d", idx[ed_g_cfrom(s, c)]);
}

void ed_g_dump(ed_eset *s, ed_sbuf *b)
{
    ed_h *vs, l;
    int *idx, i, k, nv = 0, n, nl;
    char **lines, **inner;
    ed_sbuf t, u;
    ed_v3 p, nn;

    n = ED_GN(s, ED_GV);
    vs = (ed_h *)ed_malloc((size_t)n * sizeof(ed_h));
    idx = (int *)ed_calloc((size_t)n + 1, sizeof(int));
    for (i = 1; i < n; i++)
        if (ed_g_alive(s, ED_GV, (ed_h)i))
            vs[nv++] = (ed_h)i;
    sort_s = s;
    qsort(vs, (size_t)nv, sizeof(ed_h), vcmp);
    for (i = 0; i < nv; i++)
        idx[vs[i]] = i;

    ed_sb_printf(b, "etchdown-dump 1\nv %d\n", nv);
    for (i = 0; i < nv; i++) {
        p = GV(vs[i])->p;
        ed_sb_printf(b, "%.6f %.6f %.6f\n", clean(p.x), clean(p.y),
                     clean(p.z));
    }

    /* edges */
    n = ED_GN(s, ED_GE);
    lines = (char **)ed_malloc((size_t)(n + 1) * sizeof(char *));
    for (k = 0, i = 1; i < n; i++) {
        int a, c;
        char buf[96];

        if (!ed_g_alive(s, ED_GE, (ed_h)i))
            continue;
        a = idx[GE(i)->v[0]];
        c = idx[GE(i)->v[1]];
        ed_snprintf(buf, sizeof buf, "%08d %08d %x", ED_MIN(a, c),
                    ED_MAX(a, c),
                    (unsigned)(GE(i)->fl & ~ED_ALIVE));
        if (GE(i)->cu != 0) {
            const ed_gcurve *u = ED_GUP(s, GE(i)->cu);
            size_t m = strlen(buf);

            ed_snprintf(buf + m, sizeof buf - m, " c%d r%.6f s%d", u->kind,
                        clean(u->r), u->nseg);
        }
        lines[k++] = ed_strdup(buf);
    }
    qsort(lines, (size_t)k, sizeof(char *), scmp);
    ed_sb_printf(b, "e %d\n", k);
    for (i = 0; i < k; i++) {
        ed_sb_printf(b, "%s\n", lines[i]);
        ed_free(lines[i]);
    }
    ed_free(lines);

    /* faces: normal, outer loop, then the inner loops in order */
    n = ED_GN(s, ED_GF);
    lines = (char **)ed_malloc((size_t)(n + 1) * sizeof(char *));
    for (k = 0, i = 1; i < n; i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        ed_sb_init(&t);
        nn = GF(i)->pl.n;
        loopstr(s, GF(i)->l, idx, &t);
        ed_sb_printf(&t, " : n %.6f %.6f %.6f", clean(nn.x), clean(nn.y),
                     clean(nn.z));
        for (nl = 0, l = GL(GF(i)->l)->n; l != 0; l = GL(l)->n)
            nl++;
        inner = (char **)ed_malloc((size_t)(nl + 1) * sizeof(char *));
        for (nl = 0, l = GL(GF(i)->l)->n; l != 0; l = GL(l)->n) {
            ed_sb_init(&u);
            loopstr(s, l, idx, &u);
            inner[nl++] = ed_strdup(u.s);
            ed_sb_free(&u);
        }
        qsort(inner, (size_t)nl, sizeof(char *), scmp);
        for (l = 0; (int)l < nl; l++) {
            ed_sb_printf(&t, " |%s", inner[l]);
            ed_free(inner[l]);
        }
        ed_free(inner);
        if (GF(i)->mat != 0)
            ed_sb_printf(&t, " mat %lX", (unsigned long)GF(i)->mat);
        lines[k++] = ed_strdup(t.s);
        ed_sb_free(&t);
    }
    qsort(lines, (size_t)k, sizeof(char *), scmp);
    ed_sb_printf(b, "f %d\n", k);
    for (i = 0; i < k; i++) {
        ed_sb_printf(b, "%s\n", lines[i]);
        ed_free(lines[i]);
    }
    ed_free(lines);

    /* instances: the set they show and their transform */
    n = ED_GN(s, ED_GI);
    lines = (char **)ed_malloc((size_t)(n + 1) * sizeof(char *));
    for (k = 0, i = 1; i < n; i++) {
        const ed_ginst *g = ED_GIP(s, i);

        if (!ed_g_alive(s, ED_GI, (ed_h)i))
            continue;
        ed_sb_init(&t);
        ed_sb_printf(&t, "%u", (unsigned)g->def);
        for (nl = 0; nl < 12; nl++)
            ed_sb_printf(&t, " %.6f", clean(g->m[nl / 4][nl % 4]));
        if (g->tag != 0)
            ed_sb_printf(&t, " tag %u", (unsigned)g->tag);
        if (g->mat != 0)
            ed_sb_printf(&t, " mat %u", (unsigned)g->mat);
        if (g->fl & (ED_I_HIDDEN | ED_I_LOCKED))
            ed_sb_printf(&t, " fl %u",
                         (unsigned)(g->fl & (ED_I_HIDDEN | ED_I_LOCKED)));
        lines[k++] = ed_strdup(t.s);
        ed_sb_free(&t);
    }
    qsort(lines, (size_t)k, sizeof(char *), scmp);
    if (k > 0)
        ed_sb_printf(b, "i %d\n", k);
    for (i = 0; i < k; i++) {
        ed_sb_printf(b, "%s\n", lines[i]);
        ed_free(lines[i]);
    }
    ed_free(lines);

    /* guides: "p x y z" points, "l x y z dx dy dz" lines */
    n = ED_GN(s, ED_GG);
    lines = (char **)ed_malloc((size_t)(n + 1) * sizeof(char *));
    for (k = 0, i = 1; i < n; i++) {
        const ed_gguide *g = ED_GGP(s, i);

        if (!ed_g_alive(s, ED_GG, (ed_h)i))
            continue;
        ed_sb_init(&t);
        if (g->fl & ED_D_POINT)
            ed_sb_printf(&t, "p %.6f %.6f %.6f", clean(g->p.x),
                         clean(g->p.y), clean(g->p.z));
        else
            ed_sb_printf(&t, "l %.6f %.6f %.6f %.6f %.6f %.6f",
                         clean(g->p.x), clean(g->p.y), clean(g->p.z),
                         clean(g->d.x), clean(g->d.y), clean(g->d.z));
        lines[k++] = ed_strdup(t.s);
        ed_sb_free(&t);
    }
    qsort(lines, (size_t)k, sizeof(char *), scmp);
    if (k > 0)
        ed_sb_printf(b, "g %d\n", k);
    for (i = 0; i < k; i++) {
        ed_sb_printf(b, "%s\n", lines[i]);
        ed_free(lines[i]);
    }
    ed_free(lines);
    /* dimensions: "x" then each end, "v" on a vertex or "p" a point,
       and the offset */
    n = ED_GN(s, ED_GX);
    lines = (char **)ed_malloc((size_t)(n + 1) * sizeof(char *));
    for (k = 0, i = 1; i < n; i++) {
        const ed_gdim *x = ED_GXP(s, i);
        ed_v3 p0, p1;

        if (!ed_g_alive(s, ED_GX, (ed_h)i))
            continue;
        p0 = ed_g_dimend(s, (ed_h)i, 0);
        p1 = ed_g_dimend(s, (ed_h)i, 1);
        ed_sb_init(&t);
        ed_sb_printf(&t, "%c %.6f %.6f %.6f %c %.6f %.6f %.6f "
                     "o %.6f %.6f %.6f", x->v[0] != 0 ? 'v' : 'p',
                     clean(p0.x), clean(p0.y), clean(p0.z),
                     x->v[1] != 0 ? 'v' : 'p', clean(p1.x), clean(p1.y),
                     clean(p1.z), clean(x->off.x), clean(x->off.y),
                     clean(x->off.z));
        if (x->cu != 0)         /* a radius, a diameter */
            ed_sb_add(&t, (x->fl & ED_X_DIA) ? " d" : " r");
        lines[k++] = ed_strdup(t.s);
        ed_sb_free(&t);
    }
    qsort(lines, (size_t)k, sizeof(char *), scmp);
    if (k > 0)
        ed_sb_printf(b, "x %d\n", k);
    for (i = 0; i < k; i++) {
        ed_sb_printf(b, "%s\n", lines[i]);
        ed_free(lines[i]);
    }
    ed_free(lines);
    /* section planes: "s" then the point, the normal, "a" if active */
    n = ED_GN(s, ED_GS);
    lines = (char **)ed_malloc((size_t)(n + 1) * sizeof(char *));
    for (k = 0, i = 1; i < n; i++) {
        const ed_gsect *x = ED_GSP(s, i);

        if (!ed_g_alive(s, ED_GS, (ed_h)i))
            continue;
        ed_sb_init(&t);
        ed_sb_printf(&t, "%.6f %.6f %.6f n %.6f %.6f %.6f%s",
                     clean(x->p.x), clean(x->p.y), clean(x->p.z),
                     clean(x->n.x), clean(x->n.y), clean(x->n.z),
                     (x->fl & ED_S_ACTIVE) ? " a" : "");
        lines[k++] = ed_strdup(t.s);
        ed_sb_free(&t);
    }
    qsort(lines, (size_t)k, sizeof(char *), scmp);
    if (k > 0)
        ed_sb_printf(b, "s %d\n", k);
    for (i = 0; i < k; i++) {
        ed_sb_printf(b, "%s\n", lines[i]);
        ed_free(lines[i]);
    }
    ed_free(lines);
    /* the set's own record */
    if (ed_g_def(s) != NULL)
        ed_sb_printf(b, "d %s \"%s\"\n", (ed_g_def(s)->fl & ED_DEF_COMP) ?
                     "component" : "group", ed_g_def(s)->name);
    /* tags, by handle */
    for (i = 1; i < ED_GN(s, ED_GT); i++)
        if (ed_g_alive(s, ED_GT, (ed_h)i))
            ed_sb_printf(b, "t %d \"%s\"%s\n", i, ED_GTP(s, i)->name,
                         (ED_GTP(s, i)->fl & ED_T_HIDDEN) ? " hidden" : "");
    /* materials, by handle */
    for (i = 1; i < ED_GN(s, ED_GM); i++)
        if (ed_g_alive(s, ED_GM, (ed_h)i))
            ed_sb_printf(b, "m %d %06lX \"%s\"\n", i,
                         (unsigned long)ED_GMP(s, i)->rgb,
                         ED_GMP(s, i)->name);
    ed_free(vs);
    ed_free(idx);
}
