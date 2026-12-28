/*
 * etd.c - the native model file (see etd.h).
 *
 * The C library's printf and strtod do the numbers: the program never
 * calls setlocale, so the decimal point is always '.'.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include "port/ed_port.h"
#include "io/etd.h"

#define MAXID   50000000L       /* vertex and curve ids */
#define MAXSETS 100000L
#define MAXDEEP 256             /* groups inside groups */

static const char *const unit_nm[] = { "mm", "cm", "m", "in", "ft" };
static const char *const curve_nm[] = { "", "arc", "circle", "polygon" };

/* ---- writing --------------------------------------------------------- */

void ed_etd_num(double x, char *buf)
{
    volatile double y;
    int p;

    if (x != x || x - x != 0.0 || x == 0.0) {   /* NaN, inf; -0 */
        strcpy(buf, "0");
        return;
    }
    for (p = 15; p < 17; p++) {
        sprintf(buf, "%.*g", p, x);
        y = strtod(buf, NULL);
        if (y == x)
            return;
    }
    sprintf(buf, "%.17g", x);
}

static void num(ed_sbuf *b, double x)
{
    char t[40];

    t[0] = ' ';
    ed_etd_num(x, t + 1);
    ed_sb_add(b, t);
}

static void v3(ed_sbuf *b, ed_v3 p)
{
    num(b, p.x);
    num(b, p.y);
    num(b, p.z);
}

static ed_eset *set_of(ed_model *m, int k)
{
    return k == 0 ? &m->s : m->sets[k];
}

/* the tags' file ids: 1, 2, ... in handle order (tid[h]) */
static int *tag_ids(ed_model *m, ed_sbuf *b)
{
    ed_eset *s = &m->s;
    int *tid = (int *)ed_calloc((size_t)ED_GN(s, ED_GT) + 1, sizeof(int));
    int i, n = 0;
    char *p;
    ed_gdef t;

    for (i = 1; i < ED_GN(s, ED_GT); i++) {
        if (!ed_g_alive(s, ED_GT, (ed_h)i))
            continue;
        tid[i] = ++n;
        t = *ED_GTP(s, i);
        t.name[sizeof t.name - 1] = '\0';
        for (p = t.name; *p != '\0'; p++)
            if ((unsigned char)*p < ' ')
                *p = ' ';
        ed_sb_printf(b, "tag %d %s %s\n", n, (t.fl & ED_T_HIDDEN) ?
                     "hidden" : "shown", t.name);
    }
    return tid;
}

/* the materials' file ids: 1, 2, ... in handle order (mid[h]):
   "material N RRGGBB NAME" */
static int *mat_ids(ed_model *m, ed_sbuf *b)
{
    ed_eset *s = &m->s;
    int *mid = (int *)ed_calloc((size_t)ED_GN(s, ED_GM) + 1, sizeof(int));
    int i, n = 0;
    char *p;
    ed_gmat t;

    for (i = 1; i < ED_GN(s, ED_GM); i++) {
        if (!ed_g_alive(s, ED_GM, (ed_h)i))
            continue;
        mid[i] = ++n;
        t = *ED_GMP(s, i);
        t.name[sizeof t.name - 1] = '\0';
        for (p = t.name; *p != '\0'; p++)
            if ((unsigned char)*p < ' ')
                *p = ' ';
        ed_sb_printf(b, "material %d %06lX %s\n", n,
                     (unsigned long)(t.rgb & 0xFFFFFFUL), t.name);
    }
    return mid;
}

static void write_set(ed_model *m, int k, int id, const int *fid,
                      const int *tid, const int *mid, ed_sbuf *b)
{
    ed_eset *s = set_of(m, k);
    ed_h *vid, *uid;
    ed_gloops L;
    ed_gedge *e;
    ed_gface *f;
    ed_gcurve *u;
    ed_gguide *g;
    ed_gdim *x;
    ed_ginst *in;
    int i, j, l, p, n;

    ed_sb_printf(b, "set %d\n", id);
    if (ed_g_def(s) != NULL) {
        const ed_gdef *d = ed_g_def(s);
        char nm[ED_DEF_NAME];

        /* the name as words: no line ends, one space between */
        for (i = 0; d->name[i] != '\0'; i++)
            nm[i] = (unsigned char)d->name[i] < ' ' ? ' ' : d->name[i];
        nm[i] = '\0';
        ed_sb_printf(b, "def %s %s\n", (d->fl & ED_DEF_COMP) ? "component" :
                     "group", nm);
    }
    if (s->mesh)
        ed_sb_printf(b, "mesh\n");
    vid = (ed_h *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, sizeof(ed_h));
    uid = (ed_h *)ed_calloc((size_t)ED_GN(s, ED_GU) + 1, sizeof(ed_h));
    for (n = 0, i = 1; i < ED_GN(s, ED_GV); i++) {
        if (!ed_g_alive(s, ED_GV, (ed_h)i))
            continue;
        vid[i] = (ed_h)++n;
        ed_sb_printf(b, "v %d", n);
        v3(b, ED_GVP(s, i)->p);
        ed_sb_add(b, "\n");
    }
    for (n = 0, i = 1; i < ED_GN(s, ED_GU); i++) {
        if (!ed_g_alive(s, ED_GU, (ed_h)i))
            continue;
        u = ED_GUP(s, i);
        uid[i] = (ed_h)++n;
        ed_sb_printf(b, "c %d %s", n, u->kind >= ED_CU_ARC &&
                     u->kind <= ED_CU_POLYGON ? curve_nm[u->kind] : "arc");
        v3(b, u->c);
        v3(b, u->n);
        v3(b, u->x);
        num(b, u->r);
        num(b, u->a);
        ed_sb_printf(b, " %d\n", u->nseg);
    }
    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)i))
            continue;
        e = ED_GEP(s, i);
        ed_sb_printf(b, "e %lu %lu", (unsigned long)vid[e->v[0]],
                     (unsigned long)vid[e->v[1]]);
        if (e->fl & ED_E_SOFT)
            ed_sb_add(b, " soft");
        if (e->fl & ED_E_SMOOTH)
            ed_sb_add(b, " smooth");
        if (e->fl & ED_E_HIDDEN)
            ed_sb_add(b, " hidden");
        if (e->cu != 0 && uid[e->cu] != 0)
            ed_sb_printf(b, " curve %lu", (unsigned long)uid[e->cu]);
        ed_sb_add(b, "\n");
    }
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        f = ED_GFP(s, i);
        ed_sb_add(b, "f");
        v3(b, f->pl.n);
        num(b, f->pl.d);
        /* the front's material before the loops, the back's after them
           (where a reader that does not know it stops) */
        if (ed_g_matok(&m->s, ED_FM_FRONT(f->mat)))
            ed_sb_printf(b, " mat %d", mid[ED_FM_FRONT(f->mat)]);
        ed_g_floops(s, (ed_h)i, &L);
        for (p = 0, l = 0; l < L.nl; l++) {
            ed_sb_add(b, l == 0 ? " outer" : " hole");
            for (j = 0; j < L.len[l]; j++, p++)
                ed_sb_printf(b, " %lu", (unsigned long)vid[L.v[p]]);
        }
        ed_g_lfree(&L);
        if (ed_g_matok(&m->s, ED_FM_BACK(f->mat)))
            ed_sb_printf(b, " back %d", mid[ED_FM_BACK(f->mat)]);
        ed_sb_add(b, "\n");
    }
    for (i = 1; i < ED_GN(s, ED_GG); i++) {
        if (!ed_g_alive(s, ED_GG, (ed_h)i))
            continue;
        g = ED_GGP(s, i);
        if (g->fl & ED_D_POINT) {
            ed_sb_add(b, "g point");
            v3(b, g->p);
        } else {
            ed_sb_add(b, "g line");
            v3(b, g->p);
            v3(b, g->d);
        }
        ed_sb_add(b, "\n");
    }
    /* dimensions: each end "v" and a vertex, or "p" and a point; then
       the offset */
    for (i = 1; i < ED_GN(s, ED_GX); i++) {
        if (!ed_g_alive(s, ED_GX, (ed_h)i))
            continue;
        x = ED_GXP(s, i);
        if (x->cu != 0) {
            /* a radius or diameter: its curve, where it points */
            if (uid[x->cu] == 0)
                continue;
            ed_sb_printf(b, "dim %s %lu dir", (x->fl & ED_X_DIA) ?
                         "diameter" : "radius", (unsigned long)uid[x->cu]);
            v3(b, x->off);
            ed_sb_add(b, "\n");
            continue;
        }
        ed_sb_add(b, "dim");
        for (j = 0; j < 2; j++)
            if (x->v[j] != 0 && vid[x->v[j]] != 0) {
                ed_sb_printf(b, " v %lu", (unsigned long)vid[x->v[j]]);
            } else {
                ed_sb_add(b, " p");
                v3(b, ed_g_dimend(s, (ed_h)i, j));
            }
        ed_sb_add(b, " off");
        v3(b, x->off);
        ed_sb_add(b, "\n");
    }
    /* section planes: the point, the normal, "active" */
    for (i = 1; i < ED_GN(s, ED_GS); i++) {
        if (!ed_g_alive(s, ED_GS, (ed_h)i))
            continue;
        ed_sb_add(b, "sect");
        v3(b, ED_GSP(s, i)->p);
        v3(b, ED_GSP(s, i)->n);
        if (ED_GSP(s, i)->fl & ED_S_ACTIVE)
            ed_sb_add(b, " active");
        ed_sb_add(b, "\n");
    }
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i))
            continue;
        in = ED_GIP(s, i);
        if ((int)in->def >= m->nsets || fid[in->def] < 0)
            continue;
        ed_sb_printf(b, "i set %d", fid[in->def]);
        for (j = 0; j < 3; j++)
            for (l = 0; l < 4; l++)
                num(b, in->m[j][l]);
        if (ed_g_tagok(&m->s, in->tag))
            ed_sb_printf(b, " tag %d", tid[in->tag]);
        if (ed_g_matok(&m->s, in->mat))
            ed_sb_printf(b, " mat %d", mid[in->mat]);
        if (in->fl & ED_I_HIDDEN)
            ed_sb_add(b, " hidden");
        if (in->fl & ED_I_LOCKED)
            ed_sb_add(b, " locked");
        ed_sb_add(b, "\n");
    }
    ed_free(vid);
    ed_free(uid);
}

void ed_etd_write(ed_model *m, const ed_camera *cam, ed_sbuf *b)
{
    int *fid, *order, *tid, *mid, no = 0, k, i, d, fmt;
    ed_eset *s;

    /* the sets the model uses, from the root down: file ids in order */
    fid = (int *)ed_malloc((size_t)m->nsets * sizeof(int));
    order = (int *)ed_malloc((size_t)m->nsets * sizeof(int));
    for (k = 0; k < m->nsets; k++)
        fid[k] = -1;
    fid[0] = 0;
    order[no++] = 0;
    for (k = 0; k < no; k++) {
        s = set_of(m, order[k]);
        for (i = 1; i < ED_GN(s, ED_GI); i++) {
            if (!ed_g_alive(s, ED_GI, (ed_h)i))
                continue;
            d = (int)ED_GIP(s, i)->def;
            if (d > 0 && d < m->nsets && fid[d] < 0) {
                fid[d] = no;
                order[no++] = d;
            }
        }
    }

    /* format 1 but for a mesh (2): older versions read the rest */
    for (fmt = 1, k = 0; k < no; k++)
        if (set_of(m, order[k])->mesh)
            fmt = 2;
    ed_sb_printf(b, "ETCHDOWN %d\n", fmt);
    ed_sb_printf(b, "# EtchDown %s model: text, one record a line\n",
                 ED_VERSION);
    ed_sb_printf(b, "units %s %d\n", m->units >= 0 && m->units <=
                 ED_UNIT_FT ? unit_nm[m->units] : "mm", m->prec);
    ed_sb_add(b, "tolerance");
    num(b, m->s.tol);
    ed_sb_add(b, "\n");
    if (m->bed.x > 0.0 && m->bed.y > 0.0 && m->bed.z > 0.0) {
        ed_sb_add(b, "printer");
        num(b, m->bed.x);
        num(b, m->bed.y);
        num(b, m->bed.z);
        ed_sb_printf(b, "%s%s\n", m->bedname[0] ? " " : "", m->bedname);
    }
    if (cam != NULL) {
        ed_sb_add(b, "camera");
        v3(b, cam->target);
        num(b, cam->yaw);
        num(b, cam->pitch);
        num(b, cam->dist);
        num(b, cam->fov);
        ed_sb_printf(b, " %d\n", cam->ortho ? 1 : 0);
    }
    tid = tag_ids(m, b);
    mid = mat_ids(m, b);
    ed_sb_printf(b, "sets %d\n", no);
    for (k = 0; k < no; k++)
        write_set(m, order[k], k, fid, tid, mid, b);
    ed_sb_add(b, "end\n");
    ed_free(tid);
    ed_free(mid);
    ed_free(fid);
    ed_free(order);
}

/* ---- reading --------------------------------------------------------- */

typedef struct {
    ed_model   *m;
    ed_etdinfo *inf;
    int         line;
    char      **t;          /* the words of the line */
    int         nt, capt;
    int         nsets;      /* from "sets"; 0 before it */
    int         cur;        /* the set records go into */
    char       *seen;       /* per set: had its "set" record */
    ed_h       *vm, *um;    /* file id -> handle, in the current set */
    ed_h       *tm;         /* tag file id -> handle */
    int         ntm;
    ed_h       *mm;         /* material file id -> handle */
    int         nmm;
    long        vcap, ucap;
    /* a face being read */
    ed_h       *fv, *fe;
    ed_u8      *fr;
    int        *flen;
    int         fcap, lcap;
} rd;

static int fail(rd *R, const char *fmt, const char *word)
{
    R->inf->line = R->line;
    ed_snprintf(R->inf->err, sizeof R->inf->err, fmt,
                word != NULL ? word : "");
    return 0;
}

static int get_num(rd *R, int i, double *x)
{
    char *end;
    double v;

    if (i >= R->nt)
        return fail(R, "a number is missing", NULL);
    v = strtod(R->t[i], &end);
    if (end == R->t[i] || *end != '\0' || v != v || v - v != 0.0)
        return fail(R, "\"%s\" is not a number", R->t[i]);
    *x = v;
    return 1;
}

static int get_int(rd *R, int i, long lo, long hi, long *x)
{
    char *end;
    long v;

    if (i >= R->nt)
        return fail(R, "a number is missing", NULL);
    v = strtol(R->t[i], &end, 10);
    if (end == R->t[i] || *end != '\0' || v < lo || v > hi)
        return fail(R, "\"%s\" is not a number in range", R->t[i]);
    *x = v;
    return 1;
}

static int get_v3(rd *R, int i, ed_v3 *p)
{
    return get_num(R, i, &p->x) && get_num(R, i + 1, &p->y) &&
           get_num(R, i + 2, &p->z);
}

static ed_h *grow(ed_h *a, long *cap, long need)
{
    long n = *cap ? *cap : 1024;

    while (n <= need)
        n *= 2;
    a = (ed_h *)ed_realloc(a, (size_t)n * sizeof(ed_h));
    memset(a + *cap, 0, (size_t)(n - *cap) * sizeof(ed_h));
    *cap = n;
    return a;
}

static ed_eset *cur_set(rd *R)
{
    return set_of(R->m, R->cur);
}

static int vref(rd *R, int i, ed_h *v)
{
    long id;

    if (!get_int(R, i, 1, MAXID, &id))
        return 0;
    if (id >= R->vcap || R->vm[id] == 0)
        return fail(R, "vertex %s is not in this set", R->t[i]);
    *v = R->vm[id];
    return 1;
}

static int r_vertex(rd *R)
{
    long id;
    ed_v3 p;

    if (!get_int(R, 1, 1, MAXID, &id) || !get_v3(R, 2, &p))
        return 0;
    if (id >= R->vcap)
        R->vm = grow(R->vm, &R->vcap, id);
    if (R->vm[id] != 0)
        return fail(R, "vertex %s is in the file twice", R->t[1]);
    R->vm[id] = ed_g_mkvert(cur_set(R), p);
    return 1;
}

static int r_curve(rd *R)
{
    ed_gcurve u;
    long id, k, nseg;

    memset(&u, 0, sizeof u);
    if (!get_int(R, 1, 1, MAXID, &id))
        return 0;
    for (k = ED_CU_ARC; k <= ED_CU_POLYGON; k++)
        if (R->nt > 2 && strcmp(R->t[2], curve_nm[k]) == 0)
            break;
    if (k > ED_CU_POLYGON)
        return fail(R, "unknown curve \"%s\"", R->nt > 2 ? R->t[2] : "");
    if (!get_v3(R, 3, &u.c) || !get_v3(R, 6, &u.n) || !get_v3(R, 9, &u.x) ||
        !get_num(R, 12, &u.r) || !get_num(R, 13, &u.a) ||
        !get_int(R, 14, 1, 100000L, &nseg))
        return 0;
    u.kind = (int)k;
    u.nseg = (int)nseg;
    if (id >= R->ucap)
        R->um = grow(R->um, &R->ucap, id);
    if (R->um[id] != 0)
        return fail(R, "curve %s is in the file twice", R->t[1]);
    R->um[id] = ed_g_mkcurve(cur_set(R), &u);
    return 1;
}

static int r_edge(rd *R)
{
    ed_eset *s = cur_set(R);
    ed_h a, b, e;
    ed_u32 fl = 0;
    long id;
    int i;

    if (!vref(R, 1, &a) || !vref(R, 2, &b))
        return 0;
    if (a == b)
        return fail(R, "an edge from a vertex to itself", NULL);
    if (ed_g_edge_of(s, a, b) != 0)
        return fail(R, "this edge is in the file twice", NULL);
    e = ed_g_mkedge(s, a, b);
    for (i = 3; i < R->nt; i++) {
        if (strcmp(R->t[i], "soft") == 0) {
            fl |= ED_E_SOFT;
        } else if (strcmp(R->t[i], "smooth") == 0) {
            fl |= ED_E_SMOOTH;
        } else if (strcmp(R->t[i], "hidden") == 0) {
            fl |= ED_E_HIDDEN;
        } else if (strcmp(R->t[i], "curve") == 0) {
            if (!get_int(R, ++i, 1, MAXID, &id))
                return 0;
            if (id >= R->ucap || R->um[id] == 0)
                return fail(R, "curve %s is not in this set", R->t[i]);
            ed_g_ecurve(s, e, R->um[id]);
        } else {
            R->inf->skipped++;  /* a newer flag */
        }
    }
    if (fl != 0)
        ed_g_eflags(s, e, fl, 0);
    return 1;
}

static void face_room(rd *R, int np, int nl)
{
    if (np > R->fcap) {
        while (R->fcap < np)
            R->fcap = R->fcap ? R->fcap * 2 : 256;
        R->fv = (ed_h *)ed_realloc(R->fv, (size_t)R->fcap * sizeof(ed_h));
        R->fe = (ed_h *)ed_realloc(R->fe, (size_t)R->fcap * sizeof(ed_h));
        R->fr = (ed_u8 *)ed_realloc(R->fr, (size_t)R->fcap);
    }
    if (nl > R->lcap) {
        while (R->lcap < nl)
            R->lcap = R->lcap ? R->lcap * 2 : 16;
        R->flen = (int *)ed_realloc(R->flen, (size_t)R->lcap * sizeof(int));
    }
}

static int r_face(rd *R)
{
    ed_eset *s = cur_set(R);
    ed_plane pl;
    double len2;
    long mat = 0;
    int i, j, k, np = 0, nl = 0, base;
    ed_h f, a, b, e;
    long back = 0;

    if (!get_v3(R, 1, &pl.n) || !get_num(R, 4, &pl.d))
        return 0;
    len2 = ed_v3_dot(pl.n, pl.n);
    if (len2 < 0.999999 || len2 > 1.000001)
        return fail(R, "the face's normal is not a unit vector", NULL);
    i = 5;
    if (i < R->nt && strcmp(R->t[i], "mat") == 0) {
        if (!get_int(R, i + 1, 1, R->nmm, &mat))
            return 0;
        mat = (long)R->mm[mat];
        i += 2;
    }
    if (i >= R->nt || strcmp(R->t[i], "outer") != 0)
        return fail(R, "a face needs \"outer\" and its vertices", NULL);
    face_room(R, R->nt, R->nt);
    for (; i < R->nt; i++) {
        if (strcmp(R->t[i], "back") == 0 && i + 2 == R->nt) {
            if (!get_int(R, i + 1, 1, R->nmm, &back))
                return 0;
            back = (long)R->mm[back];
            break;
        }
        if (!isdigit((unsigned char)R->t[i][0]) &&
            strcmp(R->t[i], "outer") != 0 && strcmp(R->t[i], "hole") != 0) {
            R->inf->skipped++;  /* a newer word, and what follows it */
            break;
        }
        if (strcmp(R->t[i], "outer") == 0 || strcmp(R->t[i], "hole") == 0) {
            if (nl > 0 && R->flen[nl - 1] < 3)
                return fail(R, "a loop of fewer than 3 vertices", NULL);
            if (nl > 0 && strcmp(R->t[i], "outer") == 0)
                return fail(R, "a face with two outer loops", NULL);
            R->flen[nl++] = 0;
            continue;
        }
        if (!vref(R, i, &R->fv[np]))
            return 0;
        np++;
        R->flen[nl - 1]++;
    }
    if (R->flen[nl - 1] < 3)
        return fail(R, "a loop of fewer than 3 vertices", NULL);
    /* the edges along each loop; ones the file lacks are made */
    for (base = 0, k = 0; k < nl; base += R->flen[k], k++)
        for (j = 0; j < R->flen[k]; j++) {
            a = R->fv[base + j];
            b = R->fv[base + (j + 1) % R->flen[k]];
            if (a == b)
                return fail(R, "a loop repeats a vertex", NULL);
            e = ed_g_edge_of(s, a, b);
            if (e == 0)
                e = ed_g_mkedge(s, a, b);
            R->fe[base + j] = e;
            R->fr[base + j] = (ed_u8)(ED_GEP(s, e)->v[0] != a);
        }
    f = ed_g_mkface(s, &pl, nl, R->flen, R->fe, R->fr);
    ED_GFP(s, f)->mat = ED_FM_MAKE(mat, back);
    return 1;
}

/* dim (v ID | p X Y Z) (v ID | p X Y Z) off X Y Z */
static int r_dim(rd *R)
{
    ed_eset *s = cur_set(R);
    ed_h v[2];
    ed_v3 p[2], off;
    int i, k;
    long id;

    /* dim (radius | diameter) CURVE dir X Y Z */
    if (R->nt > 1 && (strcmp(R->t[1], "radius") == 0 ||
                      strcmp(R->t[1], "diameter") == 0)) {
        if (R->nt < 7 || strcmp(R->t[3], "dir") != 0 ||
            !get_v3(R, 4, &off))
            return fail(R, "a radius without its curve and direction",
                        NULL);
        id = atol(R->t[2]);
        if (id < 1 || id >= R->ucap || R->um[id] == 0)
            return fail(R, "curve %s is not in this set", R->t[2]);
        ed_g_mkdimr(s, R->um[id], off, R->t[1][0] == 'd');
        return 1;
    }
    for (i = 1, k = 0; k < 2; k++) {
        v[k] = 0;
        p[k] = ed_v3_make(0.0, 0.0, 0.0);
        if (i < R->nt && strcmp(R->t[i], "v") == 0) {
            if (!vref(R, i + 1, &v[k]))
                return 0;
            i += 2;
        } else if (i < R->nt && strcmp(R->t[i], "p") == 0) {
            if (!get_v3(R, i + 1, &p[k]))
                return 0;
            i += 4;
        } else {
            return fail(R, "a dimension's end is \"v\" or \"p\"", NULL);
        }
    }
    if (i >= R->nt || strcmp(R->t[i], "off") != 0)
        return fail(R, "a dimension without its offset", NULL);
    if (!get_v3(R, i + 1, &off))
        return 0;
    ed_g_mkdim(s, v, p, off);
    return 1;
}

/* sect PX PY PZ NX NY NZ [active] */
static int r_sect(rd *R)
{
    ed_eset *s = cur_set(R);
    ed_v3 p, n;
    int i, on;

    if (!get_v3(R, 1, &p) || !get_v3(R, 4, &n))
        return 0;
    if (!(ed_v3_len(n) > 1e-9))
        return fail(R, "a section plane without a direction", NULL);
    on = R->nt > 7 && strcmp(R->t[7], "active") == 0;
    /* one active at most: the first */
    for (i = 1; on && i < ED_GN(s, ED_GS); i++)
        if (ed_g_alive(s, ED_GS, (ed_h)i) &&
            (ED_GSP(s, i)->fl & ED_S_ACTIVE))
            on = 0;
    ed_g_mksect(s, p, n, on ? ED_S_ACTIVE : 0);
    return 1;
}

static int r_guide(rd *R)
{
    ed_v3 p, d;
    ed_h g;

    if (R->nt > 1 && strcmp(R->t[1], "point") == 0) {
        if (!get_v3(R, 2, &p))
            return 0;
        ed_g_mkguide(cur_set(R), p, ed_v3_make(0.0, 0.0, 1.0), ED_D_POINT);
        return 1;
    }
    if (R->nt < 2 || strcmp(R->t[1], "line") != 0)
        return fail(R, "a guide is a \"line\" or a \"point\"", NULL);
    if (!get_v3(R, 2, &p) || !get_v3(R, 5, &d))
        return 0;
    if (ed_v3_dot(d, d) < 1e-20)
        return fail(R, "a guide line without a direction", NULL);
    g = ed_g_mkguide(cur_set(R), p, d, 0);
    if (fabs(ed_v3_dot(d, d) - 1.0) < 1e-12)
        ED_GGP(cur_set(R), g)->d = d;   /* as saved, to the last bit */
    return 1;
}

static int r_inst(rd *R)
{
    ed_m4 M;
    ed_h h;
    long k;
    int i, j;

    if (R->nt < 2 || strcmp(R->t[1], "set") != 0)
        return fail(R, "an instance needs \"set\" and a number", NULL);
    if (R->nsets == 0)
        return fail(R, "an instance before \"sets\"", NULL);
    if (!get_int(R, 2, 1, R->nsets - 1, &k))
        return 0;
    if (k == R->cur)
        return fail(R, "a group that holds itself", NULL);
    ed_m4_ident(&M);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 4; j++)
            if (!get_num(R, 3 + i * 4 + j, &M.m[i][j]))
                return 0;
    h = ed_g_mkinst(cur_set(R), (ed_u32)k, &M);
    for (i = 15; i < R->nt; i++) {
        if (strcmp(R->t[i], "tag") == 0 && i + 1 < R->nt) {
            if (!get_int(R, ++i, 1, R->ntm, &k))
                return 0;
            ED_GIP(cur_set(R), h)->tag = (ed_u32)R->tm[k];
        } else if (strcmp(R->t[i], "mat") == 0 && i + 1 < R->nt) {
            if (!get_int(R, ++i, 1, R->nmm, &k))
                return 0;
            ED_GIP(cur_set(R), h)->mat = (ed_u32)R->mm[k];
        } else if (strcmp(R->t[i], "hidden") == 0)
            ED_GIP(cur_set(R), h)->fl |= ED_I_HIDDEN;
        else if (strcmp(R->t[i], "locked") == 0)
            ED_GIP(cur_set(R), h)->fl |= ED_I_LOCKED;
        else
            R->inf->skipped++;
    }
    return 1;
}

/* def component|group NAME: the set's own record; the name's words
   with one space between */
static int r_def(rd *R)
{
    char nm[ED_DEF_NAME];
    size_t n = 0;
    int i;

    if (R->nt < 2 || (strcmp(R->t[1], "component") != 0 &&
                      strcmp(R->t[1], "group") != 0))
        return fail(R, "\"def\" needs \"component\" or \"group\"", NULL);
    if (ed_g_def(cur_set(R)) != NULL)
        return fail(R, "\"def\" twice in a set", NULL);
    nm[0] = '\0';
    for (i = 2; i < R->nt; i++) {
        if (i > 2 && n + 1 < sizeof nm)
            nm[n++] = ' ';
        nm[n] = '\0';
        ed_strlcpy(nm + n, R->t[i], sizeof nm - n);
        n = strlen(nm);
    }
    ed_g_setdef(cur_set(R), nm, strcmp(R->t[1], "component") == 0 ?
                ED_DEF_COMP : 0);
    return 1;
}

/* mesh: the set is a mesh (ed_eset.mesh) */
static int r_mesh(rd *R)
{
    if (R->nt != 1)
        return fail(R, "\"mesh\" takes nothing more", NULL);
    cur_set(R)->mesh = 1;
    return 1;
}

/* "tag N hidden|shown NAME", before "sets" */
static int r_tag(rd *R)
{
    char nm[ED_DEF_NAME];
    size_t n = 0;
    long k;
    int i;

    if (R->nt < 3 || (strcmp(R->t[2], "hidden") != 0 &&
                      strcmp(R->t[2], "shown") != 0))
        return fail(R, "\"tag\" needs a number and \"hidden\" or "
                    "\"shown\"", NULL);
    if (!get_int(R, 1, 1, 100000, &k))
        return 0;
    if (k != R->ntm + 1)
        return fail(R, "tag %s out of order", R->t[1]);
    nm[0] = '\0';
    for (i = 3; i < R->nt; i++) {
        if (i > 3 && n + 1 < sizeof nm)
            nm[n++] = ' ';
        nm[n] = '\0';
        ed_strlcpy(nm + n, R->t[i], sizeof nm - n);
        n = strlen(nm);
    }
    R->tm = (ed_h *)ed_realloc(R->tm, (size_t)(k + 1) * sizeof(ed_h));
    R->tm[k] = ed_g_mktag(&R->m->s, nm, strcmp(R->t[2], "hidden") == 0 ?
                          ED_T_HIDDEN : 0);
    R->ntm = (int)k;
    return 1;
}

/* "material N RRGGBB NAME", before "sets" */
static int r_mat(rd *R)
{
    char nm[ED_DEF_NAME], *end;
    size_t n = 0;
    unsigned long rgb;
    long k;
    int i;

    if (R->nt < 3)
        return fail(R, "\"material\" needs a number and a color", NULL);
    if (!get_int(R, 1, 1, ED_MAT_MAX, &k))
        return 0;
    if (k != R->nmm + 1)
        return fail(R, "material %s out of order", R->t[1]);
    rgb = strtoul(R->t[2], &end, 16);
    if (*end != '\0' || strlen(R->t[2]) != 6)
        return fail(R, "\"%s\" is not a color (RRGGBB)", R->t[2]);
    nm[0] = '\0';
    for (i = 3; i < R->nt; i++) {
        if (i > 3 && n + 1 < sizeof nm)
            nm[n++] = ' ';
        nm[n] = '\0';
        ed_strlcpy(nm + n, R->t[i], sizeof nm - n);
        n = strlen(nm);
    }
    R->mm = (ed_h *)ed_realloc(R->mm, (size_t)(k + 1) * sizeof(ed_h));
    R->mm[k] = ed_g_mkmat(&R->m->s, nm, (ed_u32)rgb);
    R->nmm = (int)k;
    return 1;
}

static int r_sets(rd *R)
{
    long n;
    int k;

    if (R->nsets != 0)
        return fail(R, "\"sets\" twice", NULL);
    if (!get_int(R, 1, 1, MAXSETS, &n))
        return 0;
    if (R->cur != 0 || R->vcap > 0)
        return fail(R, "\"sets\" after geometry", NULL);
    R->nsets = (int)n;
    for (k = 1; k < R->nsets; k++)
        ed_md_newset(R->m);
    R->seen = (char *)ed_calloc((size_t)R->nsets, 1);
    return 1;
}

static int r_set(rd *R)
{
    long k;

    if (R->nsets == 0) {
        R->nsets = 1;           /* one set: the model */
        R->seen = (char *)ed_calloc(1, 1);
    }
    if (!get_int(R, 1, 0, R->nsets - 1, &k))
        return 0;
    if (R->seen[k])
        return fail(R, "set %s twice", R->t[1]);
    R->seen[k] = 1;
    R->cur = (int)k;
    if (R->vcap)
        memset(R->vm, 0, (size_t)R->vcap * sizeof(ed_h));
    if (R->ucap)
        memset(R->um, 0, (size_t)R->ucap * sizeof(ed_h));
    return 1;
}

static int r_header(rd *R)
{
    long f;

    /* OLDCAD: the name before 2026-12-11 */
    if (R->nt != 2 || (strcmp(R->t[0], "ETCHDOWN") != 0 &&
                       strcmp(R->t[0], "OLDCAD") != 0))
        return fail(R, "not an EtchDown model", NULL);
    if (!get_int(R, 1, 1, 1000, &f))
        return 0;
    if (f > ED_ETD_FORMAT)
        return fail(R, "made by a newer EtchDown (format %s)", R->t[1]);
    return 1;
}

static int r_misc(rd *R)
{
    const char *w = R->t[0];
    ed_camera *c = &R->inf->cam;
    double x;
    long k;
    int i;

    if (strcmp(w, "units") == 0) {
        for (i = 0; i <= ED_UNIT_FT; i++)
            if (R->nt > 1 && strcmp(R->t[1], unit_nm[i]) == 0)
                break;
        if (i > ED_UNIT_FT)
            return fail(R, "unknown units \"%s\"", R->nt > 1 ? R->t[1] : "");
        R->m->units = i;
        if (R->nt > 2) {
            if (!get_int(R, 2, 0, 6, &k))
                return 0;
            R->m->prec = (int)k;
        }
    } else if (strcmp(w, "printer") == 0) {
        ed_v3 v;
        size_t n = 0;

        if (R->nt < 4 || !get_num(R, 1, &v.x) || !get_num(R, 2, &v.y) ||
            !get_num(R, 3, &v.z))
            return R->nt < 4 ? fail(R, "\"printer\" needs 3 sizes", NULL)
                             : 0;
        if (!(v.x > 0.0 && v.y > 0.0 && v.z > 0.0))
            return fail(R, "a printer bed of size 0", NULL);
        R->m->bed = v;
        R->m->bedname[0] = '\0';
        for (i = 4; i < R->nt; i++) {
            if (i > 4 && n + 1 < sizeof R->m->bedname)
                R->m->bedname[n++] = ' ';
            R->m->bedname[n] = '\0';
            ed_strlcpy(R->m->bedname + n, R->t[i],
                       sizeof R->m->bedname - n);
            n = strlen(R->m->bedname);
        }
    } else if (strcmp(w, "tolerance") == 0) {
        if (!get_num(R, 1, &x))
            return 0;
        if (x <= 0.0 || x > 1.0)
            return fail(R, "the tolerance must be over 0 and at most 1 mm",
                        NULL);
        for (i = 0; i < R->m->nsets; i++)
            set_of(R->m, i)->tol = x;
    } else if (strcmp(w, "camera") == 0) {
        if (!get_v3(R, 1, &c->target) || !get_num(R, 4, &c->yaw) ||
            !get_num(R, 5, &c->pitch) || !get_num(R, 6, &c->dist) ||
            !get_num(R, 7, &c->fov) || !get_int(R, 8, 0, 1, &k))
            return 0;
        if (c->dist <= 0.0 || c->fov <= 0.0 || c->fov >= 3.1)
            return fail(R, "a camera out of range", NULL);
        c->ortho = (int)k;
        R->inf->has_cam = 1;
    } else {
        R->inf->skipped++;
    }
    return 1;
}

/* one line: its words into R->t (the line is changed in place) */
static void words(rd *R, char *p)
{
    R->nt = 0;
    for (;;) {
        while (*p == ' ' || *p == '\t' || *p == '\r')
            p++;
        if (*p == '\0')
            break;
        if (R->nt == R->capt) {
            R->capt = R->capt ? R->capt * 2 : 64;
            R->t = (char **)ed_realloc(R->t, (size_t)R->capt *
                                       sizeof(char *));
        }
        R->t[R->nt++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\r')
            p++;
        if (*p != '\0')
            *p++ = '\0';
    }
}

static int parse(ed_model *m, const char *text, size_t len, ed_etdinfo *inf)
{
    rd R;
    char *buf, *p, *nl;
    int ok = 1, header = 0, ended = 0;
    const char *w;

    memset(&R, 0, sizeof R);
    R.m = m;
    R.inf = inf;
    buf = (char *)ed_malloc(len + 1);
    memcpy(buf, text, len);
    buf[len] = '\0';
    if (strlen(buf) != len) {
        ed_free(buf);
        R.line = 1;
        return fail(&R, "not a text file", NULL);
    }
    for (p = buf; ok && !ended && *p != '\0'; p = nl) {
        nl = strchr(p, '\n');
        if (nl != NULL)
            *nl++ = '\0';
        else
            nl = p + strlen(p);
        R.line++;
        words(&R, p);
        if (R.nt == 0 || R.t[0][0] == '#')
            continue;
        w = R.t[0];
        if (!header) {
            ok = r_header(&R);
            header = 1;
        } else if (strcmp(w, "v") == 0) {
            ok = r_vertex(&R);
        } else if (strcmp(w, "e") == 0) {
            ok = r_edge(&R);
        } else if (strcmp(w, "f") == 0) {
            ok = r_face(&R);
        } else if (strcmp(w, "c") == 0) {
            ok = r_curve(&R);
        } else if (strcmp(w, "g") == 0) {
            ok = r_guide(&R);
        } else if (strcmp(w, "dim") == 0) {
            ok = r_dim(&R);
        } else if (strcmp(w, "sect") == 0) {
            ok = r_sect(&R);
        } else if (strcmp(w, "i") == 0) {
            ok = r_inst(&R);
        } else if (strcmp(w, "set") == 0) {
            ok = r_set(&R);
        } else if (strcmp(w, "def") == 0) {
            ok = r_def(&R);
        } else if (strcmp(w, "mesh") == 0) {
            ok = r_mesh(&R);
        } else if (strcmp(w, "tag") == 0) {
            ok = r_tag(&R);
        } else if (strcmp(w, "material") == 0) {
            ok = r_mat(&R);
        } else if (strcmp(w, "sets") == 0) {
            ok = r_sets(&R);
        } else if (strcmp(w, "end") == 0) {
            ended = 1;
        } else {
            ok = r_misc(&R);
        }
    }
    if (ok && !header) {
        R.line = 1;
        ok = fail(&R, "an empty file", NULL);
    }
    ed_free(buf);
    ed_free(R.t);
    ed_free(R.tm);
    ed_free(R.mm);
    ed_free(R.seen);
    ed_free(R.vm);
    ed_free(R.um);
    ed_free(R.fv);
    ed_free(R.fe);
    ed_free(R.fr);
    ed_free(R.flen);
    return ok;
}

/* every set valid, and no group inside itself (however deep) */
static int depth_ok(ed_model *m, int k, char *state, int deep)
{
    ed_eset *s = set_of(m, k);
    int i, d;

    if (state[k] == 2)
        return 1;
    if (state[k] == 1 || deep > MAXDEEP)
        return 0;
    state[k] = 1;
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i))
            continue;
        d = (int)ED_GIP(s, i)->def;
        if (!depth_ok(m, d, state, deep + 1))
            return 0;
    }
    state[k] = 2;
    return 1;
}

static int check(ed_model *m, ed_etdinfo *inf)
{
    char *state, msg[160];
    int k, ok = 1;

    state = (char *)ed_calloc((size_t)m->nsets, 1);
    for (k = 0; ok && k < m->nsets; k++)
        if (!depth_ok(m, k, state, 0)) {
            ed_snprintf(inf->err, sizeof inf->err,
                        "a group holds itself, or groups are nested over "
                        "%d deep (set %d)", MAXDEEP, k);
            ok = 0;
        }
    ed_free(state);
    for (k = 0; ok && k < m->nsets; k++)
        if (ed_g_validate(set_of(m, k), msg, (int)sizeof msg) != 0) {
            ed_snprintf(inf->err, sizeof inf->err, "set %d is damaged: %s",
                        k, msg);
            ok = 0;
        }
    return ok;
}

int ed_etd_read(ed_model *m, const char *text, size_t len, ed_etdinfo *inf)
{
    ed_model tmp;
    ed_etdinfo again;
    int ok;

    memset(inf, 0, sizeof *inf);
    ed_md_init(&tmp);
    tmp.units = m->units;
    tmp.prec = m->prec;
    ok = parse(&tmp, text, len, inf) && check(&tmp, inf);
    ed_md_free(&tmp);
    if (!ok)
        return 0;
    /* the same text into the real model: it can't fail now */
    ed_md_new(m);
    m->s.tol = ED_G_TOL;
    parse(m, text, len, &again);
    ed_md_changed(m, ED_MD_GEOM | ED_MD_SEL | ED_MD_UNDO | ED_MD_CTX);
    return 1;
}
