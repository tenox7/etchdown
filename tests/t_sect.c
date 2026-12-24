/* t_sect.c - section planes: the cut of a face, the caps, the model's
   planes, the cut picture (the snapshot), picking through the cut. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ed_test.h"
#include "doc/model.h"
#include "geom/section.h"
#include "io/etd.h"
#include "render/msnap.h"
#include "view/pick.h"
#include "view/camera.h"

#define P(x, y, z) ed_v3_make((double)(x), (double)(y), (double)(z))

/* corners for ed_cut_face: loop after loop of indices into v; each
   crossing gets a new point at the end of v (nv grows) */
static int corners(ed_ccorner *c, const int *ix, const int *len, int nl,
                   ed_v3 *v, int *nv, const ed_plane *cut)
{
    int l, j, b = 0, n = 0, a, e;
    double da, db;

    for (l = 0; l < nl; b += len[l], l++)
        for (j = 0; j < len[l]; j++) {
            a = ix[b + j];
            e = ix[b + (j + 1) % len[l]];
            c[n].v = a;
            c[n].out = (ed_u8)ed_cut_out(cut, v[a]);
            c[n].x = -1;
            if (c[n].out != ed_cut_out(cut, v[e])) {
                da = ed_plane_dist(cut, v[a]);
                db = ed_plane_dist(cut, v[e]);
                if (fabs(da) < 1e-12 || fabs(db) < 1e-12) {
                    /* at the end that stays: that end */
                    c[n].x = fabs(da) < 1e-12 ? a : e;
                } else {
                    v[*nv] = ed_v3_lerp(v[a], v[e], da / (da - db));
                    c[n].x = (*nv)++;
                }
            }
            n++;
        }
    return n;
}

/* twice the area of the polygons of r about n: holes take theirs off */
static double area2(const ed_cutres *r, const ed_v3 *v, ed_v3 n)
{
    ed_v3 s = P(0, 0, 0), a, b;
    int l, j, at = 0;

    for (l = 0; l < r->nll; at += r->llen[l], l++)
        for (j = 0; j < r->llen[l]; j++) {
            a = v[r->idx[at + j]];
            b = v[r->idx[at + (j + 1) % r->llen[l]]];
            s = ed_v3_add(s, ed_v3_cross(a, b));
        }
    return ed_v3_dot(s, n);
}

static void t_cutface(void)
{
    static ed_ccorner c[32];    /* (static: not on the stack, where */
    static ed_v3 v[64];         /* HP's as warns at 8 KB a function) */
    ed_cutres r;
    ed_plane cut;
    int ix[16], len[3], nv, k;

    ed_cut_init(&r);
    /* a square 10 x 10 in z = 0, cut at x = 4: the part x <= 4 stays */
    v[0] = P(0, 0, 0);
    v[1] = P(10, 0, 0);
    v[2] = P(10, 10, 0);
    v[3] = P(0, 10, 0);
    for (k = 0; k < 4; k++)
        ix[k] = k;
    len[0] = 4;
    nv = 4;
    cut = ed_plane_make(P(4, 0, 0), P(1, 0, 0));
    ED_CHECK(ed_cut_out(&cut, P(5, 0, 0)) && !ed_cut_out(&cut, P(4, 0, 0)) &&
             !ed_cut_out(&cut, P(3, 0, 0)));
    corners(c, ix, len, 1, v, &nv, &cut);
    ED_CHECK(nv == 6);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 1, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 1 && r.nloop[0] == 1 && r.llen[0] == 4);
    ED_CHECK(r.nseg == 2);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 80.0, 1e-9);
    /* ... none of it, all of it */
    cut = ed_plane_make(P(-1, 0, 0), P(1, 0, 0));
    nv = 4;
    corners(c, ix, len, 1, v, &nv, &cut);
    ED_CHECK(ed_cut_face(&r, c, len, 1, v, P(0, 0, 1), &cut) ==
             ED_CUT_GONE);
    cut = ed_plane_make(P(10, 0, 0), P(1, 0, 0));
    nv = 4;
    corners(c, ix, len, 1, v, &nv, &cut);
    ED_CHECK(ed_cut_face(&r, c, len, 1, v, P(0, 0, 1), &cut) ==
             ED_CUT_ALL);

    /* with a hole 2 .. 8: the cut at x = 5 goes through the hole: one
       piece (a C), no hole left */
    v[4] = P(2, 2, 0);
    v[5] = P(2, 8, 0);
    v[6] = P(8, 8, 0);
    v[7] = P(8, 2, 0);
    for (k = 0; k < 8; k++)
        ix[k] = k;
    len[0] = len[1] = 4;
    nv = 8;
    cut = ed_plane_make(P(5, 0, 0), P(1, 0, 0));
    corners(c, ix, len, 2, v, &nv, &cut);
    ED_CHECK(nv == 12);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 1 && r.nloop[0] == 1 && r.llen[0] == 8);
    ED_CHECK(r.nseg == 4);              /* two lines, each side of it */
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 2.0 * (50.0 - 18.0), 1e-9);
    /* the cut at x = 9: the hole is whole, and still the piece's */
    cut = ed_plane_make(P(9, 0, 0), P(1, 0, 0));
    nv = 8;
    corners(c, ix, len, 2, v, &nv, &cut);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 1 && r.nloop[0] == 2 && r.llen[0] == 4 &&
             r.llen[1] == 4 && r.nseg == 2);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 2.0 * (90.0 - 36.0), 1e-9);
    /* the cut at x = 1: a strip, the hole gone */
    cut = ed_plane_make(P(1, 0, 0), P(1, 0, 0));
    nv = 8;
    corners(c, ix, len, 2, v, &nv, &cut);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 1 && r.nloop[0] == 1 && r.llen[0] == 4);

    /* the cut at x = 2, on the hole's side, the hole's side away: the
       hole opens to the line: one piece (a C), two lines */
    cut = ed_plane_make(P(2, 0, 0), P(-1, 0, 0));
    nv = 8;
    corners(c, ix, len, 2, v, &nv, &cut);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 1 && r.nloop[0] == 1 && r.llen[0] == 8 &&
             r.nseg == 4);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 2.0 * (80.0 - 36.0), 1e-9);
    /* ... the other side away: the strip beside the hole; the cut's
       lines are its border but for the hole's edge (the face ends
       there by itself) */
    cut = ed_plane_make(P(2, 0, 0), P(1, 0, 0));
    nv = 8;
    corners(c, ix, len, 2, v, &nv, &cut);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 1 && r.nloop[0] == 1 && r.llen[0] == 6 &&
             r.nseg == 4);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 2.0 * 20.0, 1e-9);

    /* a U (two legs up from a base): cut at y = 5 with the base away,
       two pieces, each a leg's top; a hole in one leg goes to it */
    v[0] = P(0, 0, 0);
    v[1] = P(9, 0, 0);
    v[2] = P(9, 10, 0);
    v[3] = P(6, 10, 0);
    v[4] = P(6, 3, 0);
    v[5] = P(3, 3, 0);
    v[6] = P(3, 10, 0);
    v[7] = P(0, 10, 0);
    v[8] = P(7, 7, 0);                  /* the hole, in the right leg */
    v[9] = P(7, 8, 0);
    v[10] = P(8, 8, 0);
    v[11] = P(8, 7, 0);
    for (k = 0; k < 12; k++)
        ix[k] = k;
    len[0] = 8;
    len[1] = 4;
    nv = 12;
    cut = ed_plane_make(P(0, 5, 0), P(0, -1, 0));
    corners(c, ix, len, 2, v, &nv, &cut);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 2 && r.nseg == 4);
    ED_CHECK(r.nloop[0] + r.nloop[1] == 3);
    /* the piece with the hole is the one at x 6 .. 9 */
    k = r.nloop[0] == 2 ? 0 : r.llen[0];
    ED_CHECK(v[r.idx[k]].x >= 6.0 - 1e-9);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 2.0 * (15.0 + 15.0 - 1.0),
                  1e-9);
    /* a corner on the plane stays: the cut at y = 10 leaves no piece */
    cut = ed_plane_make(P(0, 10, 0), P(0, -1, 0));
    nv = 12;
    corners(c, ix, len, 2, v, &nv, &cut);
    r.nseg = 0;
    ED_CHECK(ed_cut_face(&r, c, len, 2, v, P(0, 0, 1), &cut) ==
             ED_CUT_PART);
    ED_CHECK(r.np == 0 && r.nseg == 0);
    ed_cut_free(&r);
}

static void t_cap(void)
{
    ed_cutres r;
    ed_v3 v[16];
    int seg[32], k;

    ed_cut_init(&r);
    /* a square given the wrong way round, and a square in it */
    v[0] = P(0, 0, 5);
    v[1] = P(0, 10, 5);
    v[2] = P(10, 10, 5);
    v[3] = P(10, 0, 5);
    v[4] = P(4, 4, 5);
    v[5] = P(6, 4, 5);
    v[6] = P(6, 6, 5);
    v[7] = P(4, 6, 5);
    for (k = 0; k < 4; k++) {
        seg[2 * k] = k;
        seg[2 * k + 1] = (k + 1) % 4;
        seg[8 + 2 * k] = 4 + (k + 1) % 4;       /* any direction */
        seg[8 + 2 * k + 1] = 4 + k;
    }
    ed_cut_cap(&r, seg, 4, v, P(0, 0, 1));
    ED_CHECK(r.np == 1 && r.nloop[0] == 1 && r.llen[0] == 4);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 200.0, 1e-9);
    ed_cut_cap(&r, seg, 8, v, P(0, 0, 1));
    ED_CHECK(r.np == 1 && r.nloop[0] == 2 && r.llen[0] == 4 &&
             r.llen[1] == 4);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, 1)), 200.0 - 8.0, 1e-9);
    /* seen from below: the same, the other way round */
    ed_cut_cap(&r, seg, 8, v, P(0, 0, -1));
    ED_CHECK(r.np == 1 && r.nloop[0] == 2);
    ED_CHECK_NEAR(area2(&r, v, P(0, 0, -1)), 200.0 - 8.0, 1e-9);
    /* a line twice is one line; an open run closes nothing */
    seg[16] = 0;
    seg[17] = 1;
    ed_cut_cap(&r, seg, 9, v, P(0, 0, 1));
    ED_CHECK(r.np == 1 && r.nloop[0] == 2);
    ed_cut_cap(&r, seg, 3, v, P(0, 0, 1));
    ED_CHECK(r.np == 0);
    ed_cut_free(&r);
}

/* a box from the origin, w by d by h */
static void box(ed_model *m, double w, double d, double h)
{
    ed_v3 q[4];
    ed_h f = 0;
    int i;

    q[0] = P(0, 0, 0);
    q[1] = P(w, 0, 0);
    q[2] = P(w, d, 0);
    q[3] = P(0, d, 0);
    ed_md_poly(m, "Rectangle", q, 4, 1, NULL, NULL);
    for (i = 1; i < ED_GN(m->as, ED_GF); i++)
        if (ed_g_alive(m->as, ED_GF, (ed_h)i))
            f = (ed_h)i;
    ed_md_pushpull(m, f, ED_GFP(m->as, f)->pl.n.z > 0 ? h : -h, 0, NULL,
                   NULL);
}

static ed_h the_sect(ed_model *m, int active)
{
    int i;

    for (i = 1; i < ED_GN(&m->s, ED_GS); i++)
        if (ed_g_alive(&m->s, ED_GS, (ed_h)i) &&
            ((ED_GSP(&m->s, i)->fl & ED_S_ACTIVE) != 0) == active)
            return (ed_h)i;
    return 0;
}

static int valid(ed_eset *s)
{
    char msg[200];

    if (ed_g_validate(s, msg, sizeof msg)) {
        printf("  invalid: %s\n", msg);
        return 0;
    }
    return 1;
}

/* the model's planes: one active, reverse, erase, undo, the file */
static void t_planes(void)
{
    static ed_model M, N;
    static ed_etdinfo inf;
    ed_sbuf b;
    ed_plane pl;
    ed_h a, c;

    ed_md_init(&M);
    box(&M, 40, 30, 20);
    ED_CHECK(!ed_md_sect_plane(&M, &pl));
    ED_CHECK(ed_md_section(&M, P(0, 0, 15), P(0, 0, 0)) == ED_G_SHORT);
    ED_CHECK(ed_md_section(&M, P(0, 0, 15), P(0, 0, 2)) == ED_G_OK);
    ED_CHECK(ed_g_count(&M.s, ED_GS) == 1 && valid(&M.s));
    ED_CHECK(ed_md_sect_plane(&M, &pl));
    ED_CHECK_NEAR(pl.n.z, 1.0, 1e-12);
    ED_CHECK_NEAR(ed_plane_dist(&pl, P(3, 4, 15)), 0.0, 1e-12);
    /* a second one: it is the active one */
    ED_CHECK(ed_md_section(&M, P(10, 0, 0), P(1, 0, 0)) == ED_G_OK);
    ED_CHECK(ed_g_count(&M.s, ED_GS) == 2 && valid(&M.s));
    a = the_sect(&M, 1);
    c = the_sect(&M, 0);
    ED_CHECK(a != 0 && c != 0 && a != c);
    ED_CHECK(ed_md_sect_plane(&M, &pl));
    ED_CHECK_NEAR(pl.n.x, 1.0, 1e-12);
    /* the other active: the first no more; undo */
    ED_CHECK(ed_md_sect_active(&M, c, 1) == ED_G_OK);
    ED_CHECK(the_sect(&M, 1) == c && the_sect(&M, 0) == a && valid(&M.s));
    ED_CHECK(ed_md_undo(&M) && the_sect(&M, 1) == a);
    ED_CHECK(ed_md_redo(&M) && the_sect(&M, 1) == c);
    ED_CHECK(ed_md_sect_active(&M, c, 0) == ED_G_OK);
    ED_CHECK(!ed_md_sect_plane(&M, &pl));
    ED_CHECK(ed_md_sect_active(&M, c, 1) == ED_G_OK);
    /* reverse the selected one */
    ed_md_sel_set(&M, ED_SK_SECT, c, ED_SEL_SET);
    ED_CHECK(ed_md_reverse_sel(&M) == ED_G_OK);
    ED_CHECK(ed_md_sect_plane(&M, &pl));
    ED_CHECK_NEAR(pl.n.z, -1.0, 1e-12);
    ED_CHECK(valid(&M.s));
    /* the file */
    ed_sb_init(&b);
    ed_etd_write(&M, NULL, &b);
    ED_CHECK(strstr(b.s, "\nsect ") != NULL &&
             strstr(b.s, " active\n") != NULL);
    ed_md_init(&N);
    ED_CHECK(ed_etd_read(&N, b.s, b.n, &inf));
    ED_CHECK(ed_g_count(&N.s, ED_GS) == 2 && valid(&N.s));
    ED_CHECK(ed_md_sect_plane(&N, &pl));
    ED_CHECK_NEAR(pl.n.z, -1.0, 1e-12);
    ED_CHECK_NEAR(ed_plane_dist(&pl, P(0, 0, 15)), 0.0, 1e-12);
    ed_md_free(&N);
    ed_sb_free(&b);
    /* erase the selected one; undo */
    ED_CHECK(ed_md_erase_sel(&M) == ED_G_OK);
    ED_CHECK(ed_g_count(&M.s, ED_GS) == 1 && M.nsel == 0);
    ED_CHECK(!ed_md_sect_plane(&M, &pl));
    ED_CHECK(ed_md_undo(&M) && ed_g_count(&M.s, ED_GS) == 2);
    ED_CHECK(ed_md_sect_plane(&M, &pl));
    /* two active ones are not valid */
    ed_g_sectfl(&M.s, a, ED_S_ACTIVE, 0);
    ED_CHECK(ed_g_validate(&M.s, NULL, 0) != 0);
    ed_g_sectfl(&M.s, a, 0, ED_S_ACTIVE);
    ED_CHECK(valid(&M.s));
    ed_md_free(&M);
}

/* the polygons of the all-faces batch whose plane has the normal n */
static int faces_n(const ed_msnap *ms, ed_v3 n)
{
    int i, k = 0;

    for (i = 0; i < ms->allf.np; i++)
        k += fabs(ms->apl[4 * i] - n.x) + fabs(ms->apl[4 * i + 1] - n.y) +
             fabs(ms->apl[4 * i + 2] - n.z) < 1e-9;
    return k;
}

/* the area of the batch's polygons whose plane has the normal n */
static double area_n(const ed_msnap *ms, ed_v3 n)
{
    ed_v3 s = P(0, 0, 0), a, b;
    int i, l, j, k = 0, at = 0;

    for (i = 0; i < ms->allf.np; i++)
        for (l = 0; l < ms->anl[i]; at += ms->alen[k], k++, l++) {
            if (fabs(ms->apl[4 * i] - n.x) + fabs(ms->apl[4 * i + 1] - n.y) +
                fabs(ms->apl[4 * i + 2] - n.z) > 1e-9)
                continue;
            for (j = 0; j < ms->alen[k]; j++) {
                a = ms->mesh.v[ms->aidx[at + j]];
                b = ms->mesh.v[ms->aidx[at + (j + 1) % ms->alen[k]]];
                s = ed_v3_add(s, ed_v3_cross(a, b));
            }
        }
    return 0.5 * ed_v3_dot(s, n);
}

/* A box with a pocket, cut where the plane lies on faces and edges:
   the cap is the solid there, on the side that stays. */
static void t_onplane(void)
{
    static ed_model M;
    static ed_msnap ms;
    ed_v3 q[4];
    ed_h f = 0;
    int i;

    ed_md_init(&M);
    ed_ms_init(&ms);
    box(&M, 40, 30, 20);
    /* a pocket 20 x 10, 15 deep, from (10, 10) */
    q[0] = P(10, 10, 20);
    q[1] = P(30, 10, 20);
    q[2] = P(30, 20, 20);
    q[3] = P(10, 20, 20);
    ED_CHECK(ed_md_poly(&M, "Rectangle", q, 4, 1, NULL, NULL) == ED_G_OK);
    for (i = 1; i < ED_GN(M.as, ED_GF); i++)
        if (ed_g_alive(M.as, ED_GF, (ed_h)i) &&
            fabs(ED_GFP(M.as, i)->pl.n.z) > 0.5 &&
            ed_g_llen(M.as, ED_GFP(M.as, i)->l) == 4 &&
            ED_GLP(M.as, ED_GFP(M.as, i)->l)->n == 0 &&
            fabs(ed_plane_dist(&ED_GFP(M.as, i)->pl, P(0, 0, 20))) < 1e-9)
            f = (ed_h)i;
    ED_CHECK(f != 0);
    ED_CHECK(ed_md_pushpull(&M, f, ED_GFP(M.as, f)->pl.n.z > 0 ? -15 : 15,
                            0, NULL, NULL) == ED_G_OK);
    ED_CHECK(ed_g_count(M.as, ED_GF) == 11 && valid(M.as));
    /* through the wall in front of the pocket: all of the side */
    ED_CHECK(ed_md_section(&M, P(0, 5, 0), P(0, -1, 0)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    /* (the faces to the front, y less: the cap, and the pocket's far
       wall, 20 x 15) */
    ED_CHECK_NEAR(area_n(&ms, P(0, -1, 0)), 40.0 * 20.0 + 300.0, 1e-9);
    ED_CHECK(ed_md_undo(&M));
    /* through the pocket: a U */
    ED_CHECK(ed_md_section(&M, P(0, 15, 0), P(0, -1, 0)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    ED_CHECK_NEAR(area_n(&ms, P(0, -1, 0)), 40.0 * 20.0 - 300.0 + 300.0,
                  1e-9);
    ED_CHECK(ed_md_undo(&M));
    /* on the pocket's front wall: the U still; the wall's face lies in
       the plane with the solid behind it cut away: it is gone (to the
       back there is the box's back only) */
    ED_CHECK(ed_md_section(&M, P(0, 10, 0), P(0, -1, 0)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    ED_CHECK_NEAR(area_n(&ms, P(0, -1, 0)), 40.0 * 20.0 - 300.0 + 300.0,
                  1e-9);
    ED_CHECK_NEAR(area_n(&ms, P(0, 1, 0)), 40.0 * 20.0, 1e-9);
    ED_CHECK(ed_md_undo(&M));
    /* on the pocket's far wall: what stays is the block behind the
       pocket; its cut side is whole: the wall's face and the cap
       around it */
    ED_CHECK(ed_md_section(&M, P(0, 20, 0), P(0, -1, 0)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    ED_CHECK_NEAR(area_n(&ms, P(0, -1, 0)), 40.0 * 20.0, 1e-9);
    ED_CHECK(ed_md_undo(&M));
    /* on the top, the top away: nothing is cut; the bottom away: all */
    ED_CHECK(ed_md_section(&M, P(0, 0, 20), P(0, 0, 1)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    ED_CHECK(ms.allf.np == 11 && ms.ncs == 0);
    ED_CHECK(ed_md_undo(&M));
    ED_CHECK(ed_md_section(&M, P(0, 0, 20), P(0, 0, -1)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    ED_CHECK(ms.allf.np == 0);
    /* on the pocket's floor, the top away: the floor stays as it is,
       the cap is the ring around it */
    ED_CHECK(ed_md_undo(&M));
    ED_CHECK(ed_md_section(&M, P(0, 0, 5), P(0, 0, 1)) == ED_G_OK);
    ed_ms_build(&ms, &M, 0, 0);
    ED_CHECK_NEAR(area_n(&ms, P(0, 0, 1)), 40.0 * 30.0, 1e-9);
    ed_ms_free(&ms);
    ed_md_free(&M);
}

/* the cut picture of a box, and of the box as a group */
static void t_picture(void)
{
    static ed_model M;
    static ed_msnap ms;
    static ed_camera cam;
    ed_hit h;
    ed_plane pl;
    int i, k, pass;
    double hi;

    ed_md_init(&M);
    ed_ms_init(&ms);
    box(&M, 40, 30, 20);
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            /* the same box, in a group moved off the origin */
            ed_md_sel_all(&M);
            ED_CHECK(ed_md_group(&M) == ED_G_OK);
            ed_md_sel_clear(&M);        /* (selected, its edges are the
                                           selection's lines) */
        }
        ed_ms_build(&ms, &M, 0, 0);
        ED_CHECK(!ms.cut && ms.allf.np == 6 && ms.ncs == 0);
        for (i = 0, k = 0; i < ms.allf.np; i++)
            k += (ms.acls[i] & (ED_FC_CULLB | ED_FC_CULLF)) != 0;
        ED_CHECK(k == 6);               /* a closed solid */
        /* cut at z = 15, the top away */
        ED_CHECK(ed_md_section(&M, P(0, 0, 15), P(0, 0, 1)) == ED_G_OK);
        ed_ms_build(&ms, &M, 0, 0);
        ED_CHECK(ms.cut);
        /* the 4 sides (what stays), the bottom, the cap; no top */
        ED_CHECK(ms.allf.np == 6);
        ED_CHECK(faces_n(&ms, P(0, 0, -1)) == 1);
        ED_CHECK(faces_n(&ms, P(0, 0, 1)) == 1);
        ED_CHECK(ms.ncs == 8);          /* 4 lines */
        for (i = 0, k = 0, hi = -1e30; i < ms.allf.np; i++) {
            k += (ms.acls[i] & (ED_FC_CULLB | ED_FC_CULLF)) != 0;
            if (ms.apl[4 * i + 2] > 0.5)
                ED_CHECK_NEAR(ms.apl[4 * i + 3], 15.0, 1e-9);
        }
        ED_CHECK(k == 0);               /* its far side shows */
        for (i = 0; i < ms.naidx; i++)
            hi = ED_MAX(hi, ms.mesh.v[ms.aidx[i]].z);
        ED_CHECK_NEAR(hi, 15.0, 1e-9);
        /* the edges: none above the cut */
        for (i = 0, hi = -1e30; i < 2 * ms.mesh.ne; i++)
            hi = ED_MAX(hi, ms.mesh.v[ms.mesh.e[i]].z);
        ED_CHECK_NEAR(hi, 15.0, 1e-9);
        ED_CHECK(ms.mesh.ne == 8);      /* 4 of the base, 4 cut short */
        /* the frame: 4 sides and 4 arrows of 3 lines, as active */
        ED_CHECK(ms.nsl[1] == 2 * 16 && ms.nsl[0] == 0 && ms.nsl[2] == 0);
        /* not drawn, not cut, as the caller says */
        ms.nosym = 1;
        ed_ms_build(&ms, &M, 0, 0);
        ED_CHECK(ms.cut && ms.nsl[1] == 0);
        ms.nosym = 0;
        ms.nocut = 1;
        ed_ms_build(&ms, &M, 0, 0);
        ED_CHECK(!ms.cut && ms.allf.np == 6 && ms.mesh.ne == 12 &&
                 ms.nsl[1] == 2 * 16);
        ms.nocut = 0;

        /* from above, the ray down at (20, 15) meets the top first; with
           the cut, the bottom */
        ed_cam_init(&cam);
        cam.target = P(20, 15, 10);
        cam.yaw = 0.3;
        cam.pitch = 1.2;
        cam.dist = 200.0;
        ed_cam_update(&cam, 400, 300);
        ed_pick_cut(NULL, NULL);
        ED_CHECK(ed_pick_surface(&cam, &M.s, M.sets, M.nsets, 200.0, 150.0,
                                 &pl.n));
        ED_CHECK_NEAR(pl.n.z, 20.0, 1e-6);
        ED_CHECK(ed_md_sect_plane(&M, &pl));
        ed_pick_cut(&pl, NULL);
        ED_CHECK(ed_pick_cut_away(P(1, 1, 16)) &&
                 !ed_pick_cut_away(P(1, 1, 15)));
        ED_CHECK(ed_pick_surface(&cam, &M.s, M.sets, M.nsets, 200.0, 150.0,
                                 &pl.n));
        ED_CHECK_NEAR(pl.n.z, 0.0, 1e-6);
        /* the frame is picked at one of its lines, not in its middle */
        ED_CHECK(!ed_pick_sect(&cam, &M.s, M.sets, M.nsets, 200.0, 150.0,
                               5.0, &h));
        ed_pick_cut(NULL, NULL);
        ED_CHECK(ed_md_undo(&M));
        ED_CHECK(ed_g_count(&M.s, ED_GS) == 0);
    }
    ed_ms_free(&ms);
    ed_md_free(&M);
}

void t_sect(void)
{
    t_cutface();
    t_cap();
    t_planes();
    t_picture();
    t_onplane();
}
