/*
 * export.c - STL, OBJ and 3MF (see export.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "io/export.h"
#include "io/etd.h"
#include "io/zip.h"

#define MAXDEEP 256

static int *grow_i(int *a, int *cap, int need)
{
    if (need <= *cap)
        return a;
    *cap = *cap ? *cap : 256;
    while (*cap < need)
        *cap *= 2;
    return (int *)ed_realloc(a, (size_t)*cap * sizeof(int));
}

static void push_i(int **a, int *n, int *cap, int v)
{
    *a = grow_i(*a, cap, *n + 1);
    (*a)[(*n)++] = v;
}

static void add_tri(ed_xmesh *x, int a, int b, int c, int col)
{
    if (3 * (x->nt + 1) > x->capt) {
        x->capt = x->capt ? x->capt * 2 : 768;
        x->t = (int *)ed_realloc(x->t, (size_t)x->capt * sizeof(int));
        x->tc = (int *)ed_realloc(x->tc, (size_t)x->capt / 3 *
                                  sizeof(int));
        x->tf = (int *)ed_realloc(x->tf, (size_t)x->capt / 3 *
                                  sizeof(int));
    }
    x->t[3 * x->nt] = a;
    x->t[3 * x->nt + 1] = b;
    x->t[3 * x->nt + 2] = c;
    x->tc[x->nt] = col;
    x->tf[x->nt] = x->nf - 1;
    x->nt++;
}

/* a new face, its normal n (unit) */
static void add_face(ed_xmesh *x, ed_v3 n)
{
    if (x->nf + 1 > x->capf) {
        x->capf = x->capf ? x->capf * 2 : 256;
        x->fn = (double *)ed_realloc(x->fn, (size_t)x->capf * 3 *
                                     sizeof(double));
    }
    x->fn[3 * x->nf] = n.x;
    x->fn[3 * x->nf + 1] = n.y;
    x->fn[3 * x->nf + 2] = n.z;
    x->nf++;
}

/* the normal of the outer loop's n points p (Newell), placed by M */
static ed_v3 loop_normal(const ed_v3 *p, int n, const ed_m4 *M)
{
    ed_v3 s, a, b;
    double l;
    int i;

    s = ed_v3_make(0.0, 0.0, 0.0);
    for (i = 0; i < n; i++) {
        a = ed_m4_point(M, p[i]);
        b = ed_m4_point(M, p[(i + 1) % n]);
        s.x += (a.y - b.y) * (a.z + b.z);
        s.y += (a.z - b.z) * (a.x + b.x);
        s.z += (a.x - b.x) * (a.y + b.y);
    }
    l = ed_v3_len(s);
    return l > 0.0 ? ed_v3_scale(s, 1.0 / l) : ed_v3_make(0.0, 0.0, 1.0);
}

/* material h of m as an index in x->mc (added when new); -1 none */
static int mat_index(ed_xmesh *x, const ed_model *m, ed_u32 h)
{
    int i;

    if (!ed_g_matok(&m->s, h))
        return -1;
    for (i = 0; i < x->nmc; i++)
        if (strcmp(x->mn[i], ED_GMP(&m->s, h)->name) == 0)
            return i;
    if (x->nmc == x->capmc) {
        x->capmc = x->capmc ? 2 * x->capmc : 8;
        x->mc = (unsigned long *)ed_realloc(x->mc, (size_t)x->capmc *
                                            sizeof(unsigned long));
        x->mn = (char (*)[ED_DEF_NAME])ed_realloc(x->mn,
                                                  (size_t)x->capmc *
                                                  ED_DEF_NAME);
    }
    x->mc[x->nmc] = ED_GMP(&m->s, h)->rgb & 0xFFFFFFUL;
    ed_strlcpy(x->mn[x->nmc], ED_GMP(&m->s, h)->name, ED_DEF_NAME);
    return x->nmc++;
}

static int add_point(ed_xmesh *x, ed_v3 p)
{
    if (x->np + 1 > x->capp) {
        x->capp = x->capp ? x->capp * 2 : 256;
        x->p = (double *)ed_realloc(x->p, (size_t)x->capp * 3 *
                                    sizeof(double));
    }
    x->p[3 * x->np] = p.x;
    x->p[3 * x->np + 1] = p.y;
    x->p[3 * x->np + 2] = p.z;
    return x->np++;
}

static double det3(const ed_m4 *M)
{
    double a[3][3];

    ed_m4_lin3(M, a);
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
           a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
           a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
}

static void add_object(ed_xmesh *x, int id, const char *name)
{
    if (x->nob == x->capob) {
        x->capob = x->capob ? x->capob * 2 : 16;
        x->op = (int *)ed_realloc(x->op, (size_t)x->capob * sizeof(int));
        x->opol = (int *)ed_realloc(x->opol, (size_t)x->capob * sizeof(int));
        x->oid = (int *)ed_realloc(x->oid, (size_t)x->capob * sizeof(int));
        x->ot = (int *)ed_realloc(x->ot, (size_t)x->capob * sizeof(int));
        x->on = (char (*)[ED_DEF_NAME])ed_realloc(x->on, (size_t)x->capob *
                                                  ED_DEF_NAME);
    }
    x->op[x->nob] = x->np;
    x->ot[x->nob] = x->nt;
    x->opol[x->nob] = x->npn;
    x->oid[x->nob] = id;
    ed_strlcpy(x->on[x->nob], name, ED_DEF_NAME);
    x->nob++;
}

/* set k by M; sel: only the selected faces and groups (k is the active
   set) */
static void walk(ed_xmesh *x, ed_model *m, int k, const ed_m4 *M,
                 int deep, int *copies, int sel, ed_u32 imat)
{
    ed_eset *s = k == 0 ? &m->s : m->sets[k];
    int *vm, *t = NULL, tcap = 0, i, j, q, nt, flip, a, b, c, d, col;
    ed_gloops L;
    ed_gface *f;
    ed_ginst *in;
    ed_m4 A, B;
    ed_v3 n;

    if (deep > MAXDEEP)
        return;
    add_object(x, k == 0 ? 0 : ++*copies, k == 0 ? "" :
               ed_md_def_name(m, k));
    flip = det3(M) < 0.0;
    vm = (int *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, sizeof(int));
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i) ||
            (sel && !ed_md_sel(m, ED_SK_FACE, (ed_h)i)))
            continue;
        f = ED_GFP(s, i);
        col = mat_index(x, m, ED_FM_FRONT(f->mat) ? ED_FM_FRONT(f->mat) :
                        imat);
        ed_g_floops(s, (ed_h)i, &L);
        n = ed_v3_make(0.0, 0.0, 1.0);
        if (L.nl > 0)
            n = loop_normal(L.p, L.len[0], M);
        if (flip)
            n = ed_v3_scale(n, -1.0);
        add_face(x, n);
        for (j = 0; j < L.np; j++)
            if (vm[L.v[j]] == 0)
                vm[L.v[j]] = add_point(x, ed_m4_point(M, L.p[j])) + 1;
        t = grow_i(t, &tcap, 3 * (L.np + 2 * L.nl));
        nt = ed_g_tri(L.p, L.len, L.nl, f->pl.n, t);
        for (j = 0; j < nt; j++) {
            a = vm[L.v[t[3 * j]]] - 1;
            b = vm[L.v[t[3 * j + 1]]] - 1;
            c = vm[L.v[t[3 * j + 2]]] - 1;
            if (flip) {
                d = b;
                b = c;
                c = d;
            }
            add_tri(x, a, b, c, col);
            if (L.nl > 1) {     /* OBJ has no holes: the triangles */
                push_i(&x->pv, &x->npv, &x->cappv, a);
                push_i(&x->pv, &x->npv, &x->cappv, b);
                push_i(&x->pv, &x->npv, &x->cappv, c);
                push_i(&x->pn, &x->npn, &x->cappn, 3);
            }
        }
        if (L.nl == 1) {
            for (j = 0; j < L.len[0]; j++) {
                q = flip ? (L.len[0] - j) % L.len[0] : j;
                push_i(&x->pv, &x->npv, &x->cappv, vm[L.v[q]] - 1);
            }
            push_i(&x->pn, &x->npn, &x->cappn, L.len[0]);
        }
        ed_g_lfree(&L);
    }
    ed_free(vm);
    ed_free(t);
    if (x->opol[x->nob - 1] == x->npn)
        x->nob--;               /* no faces: no object */
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            (sel && !ed_md_sel(m, ED_SK_INST, (ed_h)i)))
            continue;
        in = ED_GIP(s, i);
        if (ed_g_ihidden(&m->s, in) || (int)in->def <= 0 ||
            (int)in->def >= m->nsets)
            continue;
        ed_g_instm(s, (ed_h)i, &A);
        ed_m4_mul(&B, M, &A);
        walk(x, m, (int)in->def, &B, deep + 1, copies, 0,
             ed_g_matok(&m->s, in->mat) ? in->mat : imat);
    }
}

void ed_xm_build(ed_xmesh *x, ed_model *m)
{
    ed_m4 I;
    int copies = 0;

    memset(x, 0, sizeof *x);
    ed_m4_ident(&I);
    walk(x, m, 0, &I, 0, &copies, 0, 0);
}

void ed_xm_build_sel(ed_xmesh *x, ed_model *m)
{
    ed_eset *s = &m->s;
    ed_u32 imat = 0;
    int copies = 0, d;

    memset(x, 0, sizeof *x);
    ed_md_sel_prune(m);
    /* the paint of the groups open around the context */
    for (d = 0; d < m->npath && ed_g_alive(s, ED_GI, m->path[d]); d++) {
        if (ed_g_matok(&m->s, ED_GIP(s, m->path[d])->mat))
            imat = ED_GIP(s, m->path[d])->mat;
        if ((int)ED_GIP(s, m->path[d])->def >= m->nsets)
            break;
        s = m->sets[ED_GIP(s, m->path[d])->def];
    }
    walk(x, m, m->asid, &m->axf, 0, &copies, 1, imat);
}

void ed_xm_free(ed_xmesh *x)
{
    ed_free(x->p);
    ed_free(x->t);
    ed_free(x->pv);
    ed_free(x->pn);
    ed_free(x->op);
    ed_free(x->opol);
    ed_free(x->oid);
    ed_free(x->ot);
    ed_free(x->tc);
    ed_free(x->tf);
    ed_free(x->fn);
    ed_free(x->on);
    ed_free(x->mc);
    ed_free(x->mn);
    memset(x, 0, sizeof *x);
}

/* ---- closed? ------------------------------------------------------------ */

static int ecmp(const void *pa, const void *pb)
{
    const int *a = (const int *)pa, *b = (const int *)pb;

    if (a[0] != b[0])
        return a[0] < b[0] ? -1 : 1;
    return a[1] < b[1] ? -1 : a[1] > b[1];
}

/* how many times directed edge (a, b) is in the sorted list */
static int count(const int *e, int n, int a, int b)
{
    int lo = 0, hi = n, mid, k = 0, key[2];

    key[0] = a;
    key[1] = b;
    while (lo < hi) {
        mid = (lo + hi) / 2;
        if (ecmp(e + 2 * mid, key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    while (lo < n && e[2 * lo] == a && e[2 * lo + 1] == b) {
        k++;
        lo++;
    }
    return k;
}

/* the open edges of the nt triangles t */
static int open_edges(const int *t, int nt)
{
    int n = 3 * nt, *e, k, j, bad = 0;

    if (n == 0)
        return 0;
    e = (int *)ed_malloc((size_t)n * 2 * sizeof(int));
    for (k = 0; k < nt; k++)
        for (j = 0; j < 3; j++) {
            e[2 * (3 * k + j)] = t[3 * k + j];
            e[2 * (3 * k + j) + 1] = t[3 * k + (j + 1) % 3];
        }
    qsort(e, (size_t)n, 2 * sizeof(int), ecmp);
    for (k = 0; k < n; k++)
        if (count(e, n, e[2 * k], e[2 * k + 1]) != 1 ||
            count(e, n, e[2 * k + 1], e[2 * k]) != 1)
            bad++;
    ed_free(e);
    return bad;
}

int ed_xm_open_edges(const ed_xmesh *x)
{
    return open_edges(x->t, x->nt);
}

/* ---- STL --------------------------------------------------------------- */

static ed_v3 pt(const ed_xmesh *x, int i)
{
    return ed_v3_make(x->p[3 * i], x->p[3 * i + 1], x->p[3 * i + 2]);
}

static ed_v3 tri_normal(const ed_xmesh *x, int k)
{
    ed_v3 a = pt(x, x->t[3 * k]), b = pt(x, x->t[3 * k + 1]);
    ed_v3 c = pt(x, x->t[3 * k + 2]), n;
    double l;

    n = ed_v3_cross(ed_v3_sub(b, a), ed_v3_sub(c, a));
    l = ed_v3_len(n);
    return l > 0.0 ? ed_v3_scale(n, 1.0 / l) : ed_v3_make(0.0, 0.0, 0.0);
}

static void put_v(ed_u8 *p, ed_v3 v)
{
    ed_put_f32le(p, (ed_f32)v.x);
    ed_put_f32le(p + 4, (ed_f32)v.y);
    ed_put_f32le(p + 8, (ed_f32)v.z);
}

static void text_v(ed_sbuf *b, const char *what, ed_v3 v)
{
    char n[3][40];

    ed_etd_num(v.x, n[0]);
    ed_etd_num(v.y, n[1]);
    ed_etd_num(v.z, n[2]);
    ed_sb_printf(b, "%s %s %s %s\n", what, n[0], n[1], n[2]);
}

void ed_xm_stl(const ed_xmesh *x, int ascii, ed_sbuf *b)
{
    ed_u8 rec[50], head[84];
    int k, j;

    if (ascii) {
        ed_sb_add(b, "solid EtchDown\n");
        for (k = 0; k < x->nt; k++) {
            text_v(b, "  facet normal", tri_normal(x, k));
            ed_sb_add(b, "    outer loop\n");
            for (j = 0; j < 3; j++)
                text_v(b, "      vertex", pt(x, x->t[3 * k + j]));
            ed_sb_add(b, "    endloop\n  endfacet\n");
        }
        ed_sb_add(b, "endsolid EtchDown\n");
        return;
    }
    /* binary: 80 bytes that must not start "solid", the count, then 50
       bytes a triangle, little-endian */
    memset(head, ' ', 80);
    memcpy(head, "EtchDown binary STL, mm", 21);
    ed_put_u32le(head + 80, (ed_u32)x->nt);
    ed_sb_mem(b, head, 84);
    for (k = 0; k < x->nt; k++) {
        put_v(rec, tri_normal(x, k));
        for (j = 0; j < 3; j++)
            put_v(rec + 12 + 12 * j, pt(x, x->t[3 * k + j]));
        ed_put_u16le(rec + 48, 0);
        ed_sb_mem(b, rec, 50);
    }
}

/* ---- OBJ --------------------------------------------------------------- */

void ed_xm_obj(const ed_xmesh *x, double mm, int yup, const char *unit,
               ed_sbuf *b)
{
    int k, i, j, p0, p1, q0, q1, v;
    ed_v3 p;

    ed_sb_printf(b, "# EtchDown %s OBJ: 1 unit = 1 %s, %s up\n", ED_VERSION,
                 unit, yup ? "Y" : "Z");
    for (k = 0; k < x->nob; k++) {
        if (x->oid[k] == 0)
            ed_sb_add(b, "o Model\n");
        else
            ed_sb_printf(b, "o Group%d\n", x->oid[k]);
        ed_sb_add(b, "s off\n");
        p0 = x->op[k];
        p1 = k + 1 < x->nob ? x->op[k + 1] : x->np;
        for (i = p0; i < p1; i++) {
            p = pt(x, i);
            p = ed_v3_make(p.x / mm, p.y / mm, p.z / mm);
            if (yup)
                p = ed_v3_make(p.x, p.z, -p.y);
            text_v(b, "v", p);
        }
        q0 = x->opol[k];
        q1 = k + 1 < x->nob ? x->opol[k + 1] : x->npn;
        for (v = 0, i = 0; i < q0; i++)
            v += x->pn[i];
        for (i = q0; i < q1; i++) {
            ed_sb_add(b, "f");
            for (j = 0; j < x->pn[i]; j++)
                ed_sb_printf(b, " %d", x->pv[v + j] + 1);
            ed_sb_add(b, "\n");
            v += x->pn[i];
        }
    }
}

/* ---- 3MF --------------------------------------------------------------- */

/* a number with at most 6 decimals (a nanometer), no trailing zeros */
static void num6(double v, char *t)
{
    char *e;

    sprintf(t, "%.6f", v);
    e = t + strlen(t) - 1;
    while (*e == '0')
        *e-- = '\0';
    if (*e == '.')
        *e = '\0';
    if (strcmp(t, "-0") == 0)
        strcpy(t, "0");
}

static const char ct_xml[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/"
    "content-types\">\n"
    " <Default Extension=\"rels\" ContentType=\"application/"
    "vnd.openxmlformats-package.relationships+xml\"/>\n"
    " <Default Extension=\"model\" ContentType=\"application/"
    "vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
    "</Types>\n";

static const char rels_xml[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/"
    "2006/relationships\">\n"
    " <Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" "
    "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/"
    "3dmodel\"/>\n"
    "</Relationships>\n";

/* s as XML attribute text */
static void xml_text(ed_sbuf *b, const char *s)
{
    for (; *s != '\0'; s++)
        switch (*s) {
        case '&':  ed_sb_add(b, "&amp;"); break;
        case '<':  ed_sb_add(b, "&lt;"); break;
        case '>':  ed_sb_add(b, "&gt;"); break;
        case '"':  ed_sb_add(b, "&quot;"); break;
        default:   ed_sb_printf(b, "%c", *s); break;
        }
}

void ed_xm_3mf(const ed_xmesh *x, ed_sbuf *b)
{
    ed_sbuf m;
    ed_zip z;
    char n[3][40];
    ed_v3 p;
    int k, i, p0, p1, t0, t1, bm = x->nob + 1, any;

    ed_sb_init(&m);
    ed_sb_printf(&m, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                 "<model unit=\"millimeter\" xml:lang=\"en-US\" "
                 "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/"
                 "core/2015/02\">\n"
                 " <metadata name=\"Application\">EtchDown %s</metadata>\n"
                 " <resources>\n", ED_VERSION);
    /* the materials: 0 the default, white; then those used */
    if (x->nmc > 0) {
        ed_sb_printf(&m, "  <basematerials id=\"%d\">\n", bm);
        ed_sb_add(&m, "   <base name=\"Default\" "
                  "displaycolor=\"#FFFFFFFF\"/>\n");
        for (i = 0; i < x->nmc; i++) {
            ed_sb_add(&m, "   <base name=\"");
            xml_text(&m, x->mn[i]);
            ed_sb_printf(&m, "\" displaycolor=\"#%06lXFF\"/>\n", x->mc[i]);
        }
        ed_sb_add(&m, "  </basematerials>\n");
    }
    for (k = 0; k < x->nob; k++) {
        p0 = x->op[k];
        p1 = k + 1 < x->nob ? x->op[k + 1] : x->np;
        t0 = x->ot[k];
        t1 = k + 1 < x->nob ? x->ot[k + 1] : x->nt;
        for (any = 0, i = t0; i < t1 && !any && x->tc != NULL; i++)
            any = x->tc[i] >= 0;
        if (x->oid[k] == 0)
            ed_sb_printf(&m, "  <object id=\"%d\" type=\"model\" "
                         "name=\"Model\"", k + 1);
        else
            ed_sb_printf(&m, "  <object id=\"%d\" type=\"model\" "
                         "name=\"Group %d\"", k + 1, x->oid[k]);
        if (any)
            ed_sb_printf(&m, " pid=\"%d\" pindex=\"0\"", bm);
        ed_sb_add(&m, ">\n");
        ed_sb_add(&m, "   <mesh>\n    <vertices>\n");
        for (i = p0; i < p1; i++) {
            p = pt(x, i);
            num6(p.x, n[0]);
            num6(p.y, n[1]);
            num6(p.z, n[2]);
            ed_sb_printf(&m, "     <vertex x=\"%s\" y=\"%s\" z=\"%s\"/>\n",
                         n[0], n[1], n[2]);
        }
        ed_sb_add(&m, "    </vertices>\n    <triangles>\n");
        for (i = t0; i < t1; i++) {
            ed_sb_printf(&m, "     <triangle v1=\"%d\" v2=\"%d\" "
                         "v3=\"%d\"", x->t[3 * i] - p0,
                         x->t[3 * i + 1] - p0, x->t[3 * i + 2] - p0);
            if (any && x->tc[i] >= 0)
                ed_sb_printf(&m, " pid=\"%d\" p1=\"%d\"", bm,
                             x->tc[i] + 1);
            ed_sb_add(&m, "/>\n");
        }
        ed_sb_add(&m, "    </triangles>\n   </mesh>\n  </object>\n");
    }
    ed_sb_add(&m, " </resources>\n <build>\n");
    for (k = 0; k < x->nob; k++)
        ed_sb_printf(&m, "  <item objectid=\"%d\"/>\n", k + 1);
    ed_sb_add(&m, " </build>\n</model>\n");

    ed_zip_begin(&z, b);
    ed_zip_add(&z, "[Content_Types].xml", ct_xml, sizeof ct_xml - 1);
    ed_zip_add(&z, "_rels/.rels", rels_xml, sizeof rels_xml - 1);
    ed_zip_add(&z, "3D/3dmodel.model", m.s, m.n);
    ed_zip_end(&z);
    ed_sb_free(&m);
}

/* ---- glTF 2.0 ---------------------------------------------------------- */

#define GL_FLOAT_T      5126
#define GL_UINT_T       5125
#define GL_ARRAY_T      34962
#define GL_ELEMENT_T    34963

typedef struct {
    ed_sbuf bin;                /* the buffer */
    ed_sbuf acc, view, mat, mesh, node;     /* the JSON arrays' items */
    int nacc, nmat;
    int *mid;                   /* (material + 1) * 2 + double-sided: the
                                   glTF material, or -1 */
} gltf;

/* a number for JSON: exact, with '.' (no locale is set) */
static void jnum(ed_sbuf *b, double v)
{
    char t[40];

    ed_etd_num(v, t);
    ed_sb_add(b, t);
}

/* s as a JSON string: UTF-8 as it is, other bytes as Latin-1 */
static void jstr(ed_sbuf *b, const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    int utf8 = 1, k, i;

    for (i = 0; u[i] != '\0' && utf8; i++) {
        if (u[i] < 0x80)
            continue;
        k = (u[i] & 0xE0) == 0xC0 ? 1 : (u[i] & 0xF0) == 0xE0 ? 2 :
            (u[i] & 0xF8) == 0xF0 ? 3 : -1;
        for (utf8 = k > 0; utf8 && k > 0; k--)
            utf8 = (u[++i] & 0xC0) == 0x80;
    }
    ed_sb_add(b, "\"");
    for (i = 0; u[i] != '\0'; i++) {
        if (u[i] == '"' || u[i] == '\\')
            ed_sb_printf(b, "\\%c", u[i]);
        else if (u[i] < 0x20 || (u[i] >= 0x80 && !utf8))
            ed_sb_printf(b, "\\u%04x", (unsigned)u[i]);
        else
            ed_sb_mem(b, u + i, 1);
    }
    ed_sb_add(b, "\"");
}

static void comma(ed_sbuf *b)
{
    if (b->n > 0)
        ed_sb_add(b, ",");
}

/* sRGB 0..255 to the linear 0..1 glTF wants */
static double lin(unsigned long c)
{
    double v = (double)(c & 0xFF) / 255.0;

    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}

/* the glTF material for x's material c (-1: the default), double-sided
   or not */
static int material(gltf *g, const ed_xmesh *x, int c, int ds)
{
    int *m = &g->mid[(c + 1) * 2 + ds];
    unsigned long rgb = c >= 0 ? x->mc[c] : 0xFFFFFFUL;

    if (*m >= 0)
        return *m;
    comma(&g->mat);
    ed_sb_add(&g->mat, "{\"name\":");
    jstr(&g->mat, c >= 0 ? x->mn[c] : "Default");
    ed_sb_add(&g->mat, ",\"pbrMetallicRoughness\":{\"baseColorFactor\":[");
    jnum(&g->mat, lin(rgb >> 16));
    ed_sb_add(&g->mat, ",");
    jnum(&g->mat, lin(rgb >> 8));
    ed_sb_add(&g->mat, ",");
    jnum(&g->mat, lin(rgb));
    ed_sb_add(&g->mat, ",1],\"metallicFactor\":0,\"roughnessFactor\":1}");
    if (ds)
        ed_sb_add(&g->mat, ",\"doubleSided\":true");
    ed_sb_add(&g->mat, "}");
    *m = g->nmat++;
    return *m;
}

/* n items of type ("VEC3", "SCALAR") from data d (len bytes) as a
   buffer view and an accessor; mn, mx: the min and max (VEC3), or NULL.
   Returns the accessor. */
static int accessor(gltf *g, const ed_sbuf *d, int n, const char *type,
                    int comp, int target, const double *mn, const double *mx)
{
    int i;

    comma(&g->view);
    ed_sb_printf(&g->view, "{\"buffer\":0,\"byteOffset\":%lu,"
                 "\"byteLength\":%lu,\"target\":%d}",
                 (unsigned long)g->bin.n, (unsigned long)d->n, target);
    ed_sb_mem(&g->bin, d->s, d->n);
    comma(&g->acc);
    ed_sb_printf(&g->acc, "{\"bufferView\":%d,\"componentType\":%d,"
                 "\"count\":%d,\"type\":\"%s\"", g->nacc, comp, n, type);
    if (mn != NULL) {
        for (i = 0; i < 2; i++) {
            ed_sb_add(&g->acc, i == 0 ? ",\"min\":[" : ",\"max\":[");
            jnum(&g->acc, (i == 0 ? mn : mx)[0]);
            ed_sb_add(&g->acc, ",");
            jnum(&g->acc, (i == 0 ? mn : mx)[1]);
            ed_sb_add(&g->acc, ",");
            jnum(&g->acc, (i == 0 ? mn : mx)[2]);
            ed_sb_add(&g->acc, "]");
        }
    }
    ed_sb_add(&g->acc, "}");
    return g->nacc++;
}

/* v (world, mm or a direction) as 3 floats in glTF space: Y up, s
   (1/1000: meters); the floats' own min and max kept */
static void put3(ed_sbuf *b, ed_v3 v, double s, double *mn, double *mx)
{
    ed_u8 r[12];
    ed_f32 f[3];
    int i;

    f[0] = (ed_f32)(v.x * s);
    f[1] = (ed_f32)(v.z * s);
    f[2] = (ed_f32)(-v.y * s);
    for (i = 0; i < 3; i++) {
        ed_put_f32le(r + 4 * i, f[i]);
        if (mn != NULL && (double)f[i] < mn[i])
            mn[i] = (double)f[i];
        if (mx != NULL && (double)f[i] > mx[i])
            mx[i] = (double)f[i];
    }
    ed_sb_mem(b, r, 12);
}

/* object k's triangles of material c: one primitive */
static void primitive(gltf *g, const ed_xmesh *x, int k, int c, int ds,
                      int *vf, int *vi)
{
    ed_sbuf pos, nrm, idx;
    ed_u8 r[4];
    double mn[3], mx[3];
    int t0 = x->ot[k], t1 = k + 1 < x->nob ? x->ot[k + 1] : x->nt;
    int p0 = x->op[k], p1 = k + 1 < x->nob ? x->op[k + 1] : x->np;
    int i, j, p, f, nv = 0, ni = 0, a;

    ed_sb_init(&pos);
    ed_sb_init(&nrm);
    ed_sb_init(&idx);
    for (i = 0; i < 3; i++) {
        mn[i] = 1e300;
        mx[i] = -1e300;
    }
    for (i = 0; i < p1 - p0; i++)
        vf[i] = -1;
    /* a vertex a point of a face: the faces' triangles come in a row */
    for (i = t0; i < t1; i++) {
        if (x->tc[i] != c)
            continue;
        f = x->tf[i];
        for (j = 0; j < 3; j++) {
            p = x->t[3 * i + j] - p0;
            if (vf[p] != f) {
                vf[p] = f;
                vi[p] = nv++;
                put3(&pos, pt(x, p0 + p), 0.001, mn, mx);
                put3(&nrm, ed_v3_make(x->fn[3 * f], x->fn[3 * f + 1],
                                      x->fn[3 * f + 2]), 1.0, NULL, NULL);
            }
            ed_put_u32le(r, (ed_u32)vi[p]);
            ed_sb_mem(&idx, r, 4);
            ni++;
        }
    }
    a = accessor(g, &pos, nv, "VEC3", GL_FLOAT_T, GL_ARRAY_T, mn, mx);
    accessor(g, &nrm, nv, "VEC3", GL_FLOAT_T, GL_ARRAY_T, NULL, NULL);
    accessor(g, &idx, ni, "SCALAR", GL_UINT_T, GL_ELEMENT_T, NULL, NULL);
    ed_sb_printf(&g->mesh, "{\"attributes\":{\"POSITION\":%d,"
                 "\"NORMAL\":%d},\"indices\":%d,\"material\":%d}",
                 a, a + 1, a + 2, material(g, x, c, ds));
    ed_sb_free(&pos);
    ed_sb_free(&nrm);
    ed_sb_free(&idx);
}

static const char b64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void base64(ed_sbuf *b, const ed_u8 *p, size_t n)
{
    char q[4];
    unsigned long v;
    size_t i;

    for (i = 0; i < n; i += 3) {
        v = (unsigned long)p[i] << 16;
        if (i + 1 < n)
            v |= (unsigned long)p[i + 1] << 8;
        if (i + 2 < n)
            v |= p[i + 2];
        q[0] = b64[(v >> 18) & 63];
        q[1] = b64[(v >> 12) & 63];
        q[2] = i + 1 < n ? b64[(v >> 6) & 63] : '=';
        q[3] = i + 2 < n ? b64[v & 63] : '=';
        ed_sb_mem(b, q, 4);
    }
}

void ed_xm_gltf(const ed_xmesh *x, int glb, ed_sbuf *b)
{
    gltf g;
    ed_sbuf js;
    ed_u8 h[12];
    int k, i, c, t0, t1, ds, np, first, nmesh = 0, *vf, *vi, *seen;
    char nm[64];

    memset(&g, 0, sizeof g);
    ed_sb_init(&g.bin);
    ed_sb_init(&g.acc);
    ed_sb_init(&g.view);
    ed_sb_init(&g.mat);
    ed_sb_init(&g.mesh);
    ed_sb_init(&g.node);
    ed_sb_init(&js);
    g.mid = (int *)ed_malloc((size_t)(x->nmc + 1) * 2 * sizeof(int));
    for (i = 0; i < (x->nmc + 1) * 2; i++)
        g.mid[i] = -1;
    seen = (int *)ed_malloc((size_t)(x->nmc + 1) * sizeof(int));
    for (np = 1, k = 0; k < x->nob; k++) {
        i = (k + 1 < x->nob ? x->op[k + 1] : x->np) - x->op[k];
        np = i > np ? i : np;
    }
    vf = (int *)ed_malloc((size_t)np * sizeof(int));
    vi = (int *)ed_malloc((size_t)np * sizeof(int));
    for (k = 0; k < x->nob; k++) {
        t0 = x->ot[k];
        t1 = k + 1 < x->nob ? x->ot[k + 1] : x->nt;
        if (t1 <= t0)
            continue;
        ds = open_edges(x->t + 3 * t0, t1 - t0) > 0;
        comma(&g.mesh);
        comma(&g.node);
        if (x->on[k][0] != '\0')
            ed_strlcpy(nm, x->on[k], sizeof nm);
        else if (x->oid[k] == 0)
            ed_strlcpy(nm, "Model", sizeof nm);
        else
            ed_snprintf(nm, sizeof nm, "Group %d", x->oid[k]);
        ed_sb_add(&g.mesh, "{\"name\":");
        jstr(&g.mesh, nm);
        ed_sb_add(&g.mesh, ",\"primitives\":[");
        ed_sb_add(&g.node, "{\"name\":");
        jstr(&g.node, nm);
        ed_sb_printf(&g.node, ",\"mesh\":%d}", nmesh++);
        /* the materials in the order the triangles use them */
        for (i = 0; i <= x->nmc; i++)
            seen[i] = 0;
        for (first = 1, i = t0; i < t1; i++) {
            c = x->tc[i];
            if (seen[c + 1])
                continue;
            seen[c + 1] = 1;
            if (!first)
                ed_sb_add(&g.mesh, ",");
            first = 0;
            primitive(&g, x, k, c, ds, vf, vi);
        }
        ed_sb_add(&g.mesh, "]}");
    }
    ed_free(vf);
    ed_free(vi);
    ed_free(seen);
    ed_free(g.mid);

    ed_sb_printf(&js, "{\"asset\":{\"version\":\"2.0\","
                 "\"generator\":\"EtchDown %s\"},\"scene\":0,"
                 "\"scenes\":[{\"name\":\"Scene\"", ED_VERSION);
    if (nmesh > 0) {
        ed_sb_add(&js, ",\"nodes\":[0");
        for (i = 1; i < nmesh; i++)
            ed_sb_printf(&js, ",%d", i);
        ed_sb_add(&js, "]");
    }
    ed_sb_add(&js, "}]");
    if (nmesh > 0) {
        ed_sb_add(&js, ",\"nodes\":[");
        ed_sb_mem(&js, g.node.s, g.node.n);
        ed_sb_add(&js, "],\"meshes\":[");
        ed_sb_mem(&js, g.mesh.s, g.mesh.n);
        ed_sb_add(&js, "],\"materials\":[");
        ed_sb_mem(&js, g.mat.s, g.mat.n);
        ed_sb_add(&js, "],\"accessors\":[");
        ed_sb_mem(&js, g.acc.s, g.acc.n);
        ed_sb_add(&js, "],\"bufferViews\":[");
        ed_sb_mem(&js, g.view.s, g.view.n);
        ed_sb_printf(&js, "],\"buffers\":[{\"byteLength\":%lu",
                     (unsigned long)g.bin.n);
        if (!glb) {
            ed_sb_add(&js, ",\"uri\":\"data:application/octet-stream;"
                      "base64,");
            base64(&js, (const ed_u8 *)g.bin.s, g.bin.n);
            ed_sb_add(&js, "\"");
        }
        ed_sb_add(&js, "}]");
    }
    ed_sb_add(&js, "}");
    if (!glb) {
        ed_sb_mem(b, js.s, js.n);
        ed_sb_add(b, "\n");
    } else {
        /* 12 bytes of header, then the JSON chunk (blanks to a 4 byte
           end) and the BIN chunk; little-endian */
        while (js.n % 4 != 0)
            ed_sb_add(&js, " ");
        memcpy(h, "glTF", 4);
        ed_put_u32le(h + 4, 2);
        ed_put_u32le(h + 8, (ed_u32)(12 + 8 + js.n +
                                     (g.bin.n > 0 ? 8 + g.bin.n : 0)));
        ed_sb_mem(b, h, 12);
        ed_put_u32le(h, (ed_u32)js.n);
        memcpy(h + 4, "JSON", 4);
        ed_sb_mem(b, h, 8);
        ed_sb_mem(b, js.s, js.n);
        if (g.bin.n > 0) {
            ed_put_u32le(h, (ed_u32)g.bin.n);
            memcpy(h + 4, "BIN", 4);    /* and its NUL */
            ed_sb_mem(b, h, 8);
            ed_sb_mem(b, g.bin.s, g.bin.n);
        }
    }
    ed_sb_free(&js);
    ed_sb_free(&g.bin);
    ed_sb_free(&g.acc);
    ed_sb_free(&g.view);
    ed_sb_free(&g.mat);
    ed_sb_free(&g.mesh);
    ed_sb_free(&g.node);
}
