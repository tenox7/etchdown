/* scene.c - scene builder: axes, printer bed, the scale figure, model
   and navigation LOD as batches. */
#include <math.h>
#include "port/ed_port.h"
#include "render/scene.h"

#define AXIS_LEN  1.0e6         /* "infinite" axes, mm */
#define SMALL     12            /* a part with more edges is complex */
#define BIG       0.1           /* LOD 2 keeps parts this big (x model) */
#define BED_BACK  0.004         /* the bed, this much farther from the eye
                                   (of its distance) */

/* The scale figure (UX_SPEC 4.4): a banana, flat, about 190 mm tall,
   standing on its tip and turned to the eye about the blue axis, like
   SketchUp's person; faint and see-through.  It is drawn lying first:
   its middle line an arc of radius FIG_R over 2 FIG_A radians, FIG_N
   steps a side; then stood up, its tip on the ground at its foot. */
#define FIG_N   12
#define FIG_R   150.0
#define FIG_A   0.56
#define FIG_H   18.0            /* half its thickness at the middle */
#define FIG_NE  (3 * FIG_N + 11)
#define F_TOP(i) (i)
#define F_BOT(i) (FIG_N + 1 + (i))
#define F_T1    (2 * FIG_N + 2)         /* the neck, top side */
#define F_T2    (2 * FIG_N + 3)
#define F_T3    (2 * FIG_N + 4)
#define F_B1    (2 * FIG_N + 5)         /* ... and bottom side */
#define F_B2    (2 * FIG_N + 6)
#define F_B3    (2 * FIG_N + 7)
#define F_NT    (2 * FIG_N + 8)         /* the tip */
#define F_NE    (2 * FIG_N + 9)
#define F_NB    (2 * FIG_N + 10)
#define F_RIDGE(i) (2 * FIG_N + 10 + (i))       /* i 1 .. FIG_N - 1 */

typedef char ed_fig_nv_ok[ED_FIG_NV == 3 * FIG_N + 10 ? 1 : -1];

static double fig_p[ED_FIG_NV][2];      /* mm along the eye's right, up
                                           (blue) */
static int    fig_e[2 * FIG_NE];
static int    fig_idx[2 * FIG_N + 15];
static const int fig_len[3] = { 2 * FIG_N + 6, 4, 5 };
static const int fig_nl[3] = { 1, 1, 1 };
static const unsigned long fig_rgb[3] = {
    0xF4DC78UL, 0xA88A5CUL, 0xA88A5CUL  /* pale yellow, the brown ends */
};
static int    fig_ready;

/* the arc's point at angle t and radius r */
static void fig_arc(double t, double r, double *p)
{
    p[0] = r * sin(t);
    p[1] = FIG_R + FIG_H - r * cos(t);
}

/* p = q + u d + w n */
static void fig_at(double *p, const double *q, const double *d,
                   const double *n, double u, double w)
{
    p[0] = q[0] + u * d[0] + w * n[0];
    p[1] = q[1] + u * d[1] + w * n[1];
}

static void fig_init(void)
{
    /* the neck's corners: how far along it, half its width there */
    static const double neck[3][2] = {
        { 10.0, 4.2 }, { 21.0, 4.0 }, { 25.0, 4.6 }
    };
    /* the outline's other edges and the lines across the ends */
    static const int more[26] = {
        F_TOP(FIG_N), F_T1, F_T1, F_T2, F_T2, F_T3, F_T3, F_B3, F_B3, F_B2,
        F_B2, F_B1, F_B1, F_BOT(FIG_N), F_BOT(0), F_NB, F_NB, F_NE,
        F_NE, F_NT, F_NT, F_TOP(0), F_TOP(0), F_BOT(0), F_T2, F_B2
    };
    double t, u, h, q[2], d[2], n[2], a0, b0;
    int i, k = 0, low = 0;

    for (i = 0; i <= FIG_N; i++) {
        t = -FIG_A + 2.0 * FIG_A * i / FIG_N;
        u = (double)i / FIG_N;
        h = FIG_H * pow(4.0 * u * (1.0 - u), 0.45);
        if (h < 4.0 + u)
            h = 4.0 + u;
        fig_arc(t, FIG_R - h, fig_p[F_TOP(i)]);
        fig_arc(t, FIG_R + h, fig_p[F_BOT(i)]);
        if (i > 0 && i < FIG_N)
            fig_arc(t, FIG_R - 0.3 * h, fig_p[F_RIDGE(i)]);
    }
    /* the neck goes on from the arc's end, bent up a little */
    fig_arc(FIG_A, FIG_R, q);
    d[0] = cos(FIG_A + 0.2);
    d[1] = sin(FIG_A + 0.2);
    n[0] = -d[1];
    n[1] = d[0];
    for (i = 0; i < 3; i++) {
        fig_at(fig_p[F_T1 + i], q, d, n, neck[i][0], neck[i][1]);
        fig_at(fig_p[F_B1 + i], q, d, n, neck[i][0], -neck[i][1]);
    }
    /* the tip: a short blunt point back from the other end */
    fig_arc(-FIG_A, FIG_R, q);
    d[0] = -cos(FIG_A);
    d[1] = sin(FIG_A);
    n[0] = sin(FIG_A);
    n[1] = cos(FIG_A);
    fig_at(fig_p[F_NT], q, d, n, 4.5, 2.6);
    fig_at(fig_p[F_NE], q, d, n, 6.5, 0.0);
    fig_at(fig_p[F_NB], q, d, n, 4.5, -2.6);
    /* stand it up, stem on top: its lowest end (the tip) is the foot */
    for (i = 1; i < ED_FIG_NV; i++)
        if (fig_p[i][0] < fig_p[low][0])
            low = i;
    a0 = fig_p[low][0];
    b0 = fig_p[low][1];
    for (i = 0; i < ED_FIG_NV; i++) {
        t = fig_p[i][0];
        fig_p[i][0] = b0 - fig_p[i][1];
        fig_p[i][1] = t - a0;
    }

    for (i = 0; i < FIG_N; i++) {
        fig_e[k++] = F_TOP(i);
        fig_e[k++] = F_TOP(i + 1);
        fig_e[k++] = F_BOT(i);
        fig_e[k++] = F_BOT(i + 1);
    }
    for (i = 0; i < 26; i++)
        fig_e[k++] = more[i];
    for (i = 1; i < FIG_N - 1; i++) {
        fig_e[k++] = F_RIDGE(i);
        fig_e[k++] = F_RIDGE(i + 1);
    }

    /* faces: the body with the neck, the stem's cut end, the tip */
    k = 0;
    for (i = 0; i <= FIG_N; i++)
        fig_idx[k++] = F_TOP(i);
    fig_idx[k++] = F_T1;
    fig_idx[k++] = F_T2;
    fig_idx[k++] = F_B2;
    fig_idx[k++] = F_B1;
    for (i = FIG_N; i >= 0; i--)
        fig_idx[k++] = F_BOT(i);
    fig_idx[k++] = F_T2;
    fig_idx[k++] = F_T3;
    fig_idx[k++] = F_B3;
    fig_idx[k++] = F_B2;
    fig_idx[k++] = F_BOT(0);
    fig_idx[k++] = F_NB;
    fig_idx[k++] = F_NE;
    fig_idx[k++] = F_NT;
    fig_idx[k++] = F_TOP(0);
    fig_ready = 1;
}

static void free_lod(ed_scene *s)
{
    int i;

    for (i = 0; i <= ED_LOD_MAX; i++) {
        ed_free(s->se[i]);
        ed_free(s->be[i]);
        s->se[i] = NULL;
        s->be[i] = NULL;
        s->nse[i] = 0;
        s->nbe[i] = 0;
    }
    ed_free(s->bv);
    s->bv = NULL;
    s->nbv = 0;
    s->lodok = 0;
}

/* The positive axes, each in two at the bed's corner on it (x, y, z;
   0: not cut) */
static void axes_cut(ed_scene *s, double x, double y, double z)
{
    double at[3];
    int i, k;

    at[0] = x;
    at[1] = y;
    at[2] = z;
    for (i = 0; i < 3; i++) {
        s->axv[4 + i] = ed_v3_make(i == 0 ? x : 0.0, i == 1 ? y : 0.0,
                                   i == 2 ? z : 0.0);
        k = 4 * i;
        if (at[i] > 0.0) {
            s->axpe[k] = 0;
            s->axpe[k + 1] = 4 + i;
            s->axpe[k + 2] = 4 + i;
            s->axpe[k + 3] = 1 + i;
            s->naxp[i] = 2;
        } else {
            s->axpe[k] = 0;
            s->axpe[k + 1] = 1 + i;
            s->naxp[i] = 1;
        }
    }
}

void ed_scn_init(ed_scene *s)
{
    int i;

    s->mesh = NULL;
    for (i = 0; i <= ED_LOD_MAX; i++) {
        s->se[i] = NULL;
        s->be[i] = NULL;
        s->nse[i] = 0;
        s->nbe[i] = 0;
    }
    s->bv = NULL;
    s->nbv = 0;
    s->lodok = 0;
    for (i = 0; i < 4; i++) {
        s->axv[i] = ed_v3_make(i == 1 ? AXIS_LEN : 0.0,
                               i == 2 ? AXIS_LEN : 0.0,
                               i == 3 ? AXIS_LEN : 0.0);
        s->axn[i] = ed_v3_scale(s->axv[i], -1.0);
    }
    for (i = 0; i < 3; i++) {
        s->axe[2 * i] = 0;
        s->axe[2 * i + 1] = i + 1;
    }
    axes_cut(s, 0.0, 0.0, 0.0);
    s->bedv = NULL;
    s->bedp = NULL;
    s->bede = NULL;
    s->nbedv = s->nbox = s->ngrid = 0;
    s->fig.v = s->figv;
    s->fig.nv = ED_FIG_NV;
    s->fig.idx = fig_idx;
    s->fig.llen = fig_len;
    s->fig.nloop = fig_nl;
    s->fig.np = 0;
    s->fig.color = ED_COL_WHITE;
    s->fig.cls = NULL;
    s->fig.pl = NULL;
    s->fig.rgb = fig_rgb;
    s->fig.mrgb = NULL;
    s->fig.vn = NULL;
    s->fig.xv = NULL;
    s->fig.nxv = 0;
    s->fig.key = 0;
    s->mkey = 0;
    s->nb = 0;
    s->nxb = 0;
    s->edges = 0;
}

void ed_scn_free(ed_scene *s)
{
    free_lod(s);
    ed_free(s->bedv);
    ed_free(s->bedp);
    ed_free(s->bede);
    ed_scn_init(s);
}

void ed_scn_set_bed(ed_scene *s, double x, double y, double z)
{
    ed_box b;
    double step = 10.0, t;
    int i, bit, n, k;

    ed_free(s->bedv);
    ed_free(s->bedp);
    ed_free(s->bede);
    s->bedv = NULL;
    s->bedp = NULL;
    s->bede = NULL;
    s->nbedv = s->nbox = s->ngrid = 0;
    axes_cut(s, 0.0, 0.0, 0.0);
    if (!(x > 0.0 && y > 0.0 && z > 0.0))
        return;
    axes_cut(s, x, y, z);
    while (x / step > 100.0 || y / step > 100.0)
        step *= 10.0;
    /* the lines inside the box, each way */
    n = (int)ceil(x / step - 1e-9) - 1 + (int)ceil(y / step - 1e-9) - 1;
    s->bedv = (ed_v3 *)ed_malloc((8 + 2 * n) * sizeof(ed_v3));
    s->bedp = (ed_v3 *)ed_malloc((8 + 2 * n) * sizeof(ed_v3));
    s->bede = (int *)ed_malloc((24 + 2 * n) * sizeof(int));
    b.lo = ed_v3_make(0.0, 0.0, 0.0);
    b.hi = ed_v3_make(x, y, z);
    for (i = 0; i < 8; i++)
        s->bedv[s->nbedv++] = ed_box_corner(&b, i);
    k = 0;                      /* corner 0's three first: on the axes */
    for (i = 0; i < 8; i++)
        for (bit = 1; bit <= 4; bit <<= 1)
            if (!(i & bit)) {
                s->bede[k++] = i;
                s->bede[k++] = i | bit;
            }
    s->nbox = 12;
    for (t = step; t < x - 1e-9; t += step) {
        s->bede[k++] = s->nbedv;
        s->bedv[s->nbedv++] = ed_v3_make(t, 0.0, 0.0);
        s->bede[k++] = s->nbedv;
        s->bedv[s->nbedv++] = ed_v3_make(t, y, 0.0);
        s->ngrid++;
    }
    for (t = step; t < y - 1e-9; t += step) {
        s->bede[k++] = s->nbedv;
        s->bedv[s->nbedv++] = ed_v3_make(0.0, t, 0.0);
        s->bede[k++] = s->nbedv;
        s->bedv[s->nbedv++] = ed_v3_make(x, t, 0.0);
        s->ngrid++;
    }
}

static void add_box(ed_scene *s, const ed_box *b, int keep2)
{
    int i, bit, base = s->nbv, lvl;

    for (i = 0; i < 8; i++)
        s->bv[s->nbv++] = ed_box_corner(b, i);
    for (i = 0; i < 8; i++)
        for (bit = 1; bit <= 4; bit <<= 1) {
            if (i & bit)
                continue;
            for (lvl = 1; lvl <= ED_LOD_MAX; lvl++) {
                if (lvl == 2 && !keep2)
                    continue;
                s->be[lvl][2 * s->nbe[lvl]] = base + i;
                s->be[lvl][2 * s->nbe[lvl] + 1] = base + (i | bit);
                s->nbe[lvl]++;
            }
        }
}

void ed_scn_set_mesh(ed_scene *s, const ed_wmesh *m)
{
    free_lod(s);
    s->mesh = m;
    s->mkey = 0;
}

static void make_lod(ed_scene *s)
{
    const ed_wmesh *m = s->mesh;
    const ed_wpart *p;
    int i, j, lvl, nsmall = 0, ncomplex = 0, keep2;
    double big;

    s->lodok = 1;
    for (i = 0; i < m->np; i++) {
        if (m->part[i].ne <= SMALL)
            nsmall += m->part[i].ne;
        else
            ncomplex++;
    }
    for (lvl = 1; lvl <= ED_LOD_MAX; lvl++) {
        s->se[lvl] = (int *)ed_malloc((2 * nsmall + 1) * sizeof(int));
        s->be[lvl] = (int *)ed_malloc((24 * ncomplex + 1) * sizeof(int));
    }
    s->bv = (ed_v3 *)ed_malloc((8 * ncomplex + 1) * sizeof(ed_v3));

    big = BIG * ed_box_radius(&m->box);
    for (i = 0; i < m->np; i++) {
        p = &m->part[i];
        keep2 = (i % 2 == 0) || ed_box_radius(&p->box) >= big;
        if (p->ne > SMALL) {
            add_box(s, &p->box, keep2);
            continue;
        }
        for (j = p->first; j < p->first + p->ne; j++)
            for (lvl = 1; lvl <= ED_LOD_MAX; lvl++) {
                if (lvl == 2 && !keep2)
                    continue;
                s->se[lvl][2 * s->nse[lvl]] = m->e[2 * j];
                s->se[lvl][2 * s->nse[lvl] + 1] = m->e[2 * j + 1];
                s->nse[lvl]++;
            }
    }
}

static void batch(ed_scene *s, const ed_v3 *v, int nv, const int *e, int ne,
                  int color, int dash)
{
    ed_lbatch *b;

    if (ne <= 0 || s->nb >= ED_SCN_MAXB)
        return;
    b = &s->b[s->nb++];
    b->v = v;
    b->nv = nv;
    b->e = e;
    b->ne = ne;
    b->color = color;
    b->dash = dash;
    b->width = 1;
    b->ef = NULL;
    b->key = 0;
}

/* The bed for this frame, BED_BACK farther from the eye on the same
   pixels: a line of it in a face's plane is then behind the face, not
   at its depth (where faces and lines take turns: dashes). */
static void bed_back(ed_scene *s, const ed_camera *c)
{
    ed_v3 d = ed_v3_scale(c->fwd, BED_BACK * c->dist);
    int i;

    for (i = 0; i < s->nbedv; i++)
        s->bedp[i] = c->ortho ? ed_v3_add(s->bedv[i], d)
                   : ed_v3_add(c->eye,
                               ed_v3_scale(ed_v3_sub(s->bedv[i], c->eye),
                                           1.0 + BED_BACK));
}

void ed_scn_build(ed_scene *s, const ed_camera *c, const ed_style *st,
                  int lod, ed_bg *bg)
{
    /* On 1-bit displays the axes differ by pattern (UX_SPEC 4.1). */
    static const int mono_dash[3] = {
        ED_DASH_SOLID, ED_DASH_LONG, ED_DASH_SHORT
    };
    const ed_wmesh *m = s->mesh;
    ed_v3 foot;
    int k, before;

    s->nb = 0;
    /* the bed under the axes; where they run along its edges, the axes
       alone */
    if (st->bed && s->nbox > 0) {
        bed_back(s, c);
        k = st->axes ? 3 : 0;
        batch(s, s->bedp, s->nbedv, s->bede + 2 * k, s->nbox - k,
              ED_COL_BED, ED_DASH_SOLID);
        batch(s, s->bedp, s->nbedv, s->bede + 2 * s->nbox, s->ngrid,
              ED_COL_BEDGRID, st->mono ? ED_DASH_DOT : ED_DASH_SOLID);
    }
    if (st->axes)
        for (k = 0; k < 3; k++) {
            batch(s, s->axv, 7, &s->axpe[4 * k], s->naxp[k],
                  ED_COL_RED + k, st->mono ? mono_dash[k] : ED_DASH_SOLID);
            batch(s, s->axn, 4, &s->axe[2 * k], 1, ED_COL_RED + k,
                  ED_DASH_DOT);
        }
    /* the figure faces the eye about the blue axis: upright, in the
       plane of the eye's right (always level) and blue */
    s->fig.np = 0;
    if (st->figure) {
        if (!fig_ready)
            fig_init();
        foot = ed_v3_make(ED_FIG_X, ED_FIG_Y, 0.0);
        for (k = 0; k < ED_FIG_NV; k++) {
            s->figv[k] = ed_v3_add(foot, ed_v3_scale(c->right,
                                                     fig_p[k][0]));
            s->figv[k].z = fig_p[k][1];
        }
        s->fig.np = 3;
        batch(s, s->figv, ED_FIG_NV, fig_e, FIG_NE, ED_COL_FIGURE,
              st->mono ? ED_DASH_DOT : ED_DASH_SOLID);
    }

    before = s->nb;
    if (lod < 0)
        lod = 0;
    if (lod > ED_LOD_MAX)
        lod = ED_LOD_MAX;
    if (m != NULL && m->ne > 0) {
        if (lod > 0 && !s->lodok)
            make_lod(s);
        if (lod == 0) {
            batch(s, m->v, m->nv, m->e, m->ne, ED_COL_EDGE, ED_DASH_SOLID);
            if (s->nb > before) {
                s->b[s->nb - 1].ef = s->ef;
                s->b[s->nb - 1].key = s->mkey;
            }
        } else {
            batch(s, m->v, m->nv, s->se[lod], s->nse[lod], ED_COL_EDGE,
                  ED_DASH_SOLID);
            batch(s, s->bv, s->nbv, s->be[lod], s->nbe[lod], ED_COL_EDGE,
                  ED_DASH_SOLID);
        }
    }
    s->edges = 0;
    for (k = before; k < s->nb; k++)
        s->edges += s->b[k].ne;
    for (k = 0; k < s->nxb; k++) {
        if (s->xb[k] == NULL)
            continue;
        before = s->nb;
        batch(s, s->xb[k]->v, s->xb[k]->nv, s->xb[k]->e, s->xb[k]->ne,
              s->xb[k]->color, s->xb[k]->dash);
        if (s->nb > before)
            s->b[before].width = s->xb[k]->width;
    }

    bg->ground = st->ground && !c->ortho && !st->mono;
    bg->horizon = c->ortho ? (double)c->h : ed_cam_horizon(c);
}

void ed_scn_depth(const ed_scene *s, ed_pbatch *model)
{
    model->xv = s->fig.np > 0 ? s->figv : NULL;
    model->nxv = s->fig.np > 0 ? ED_FIG_NV : 0;
}

void ed_scn_faces(ed_scene *s, ed_backend *be, ed_pbatch *model)
{
    ed_scn_depth(s, model);
    be->faces(be, model);
    if (s->fig.np > 0)
        be->faces(be, &s->fig);
}
