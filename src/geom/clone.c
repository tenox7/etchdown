/*
 * clone.c - geometry from one set into another, exactly as it is (for
 * Make Group and for copies of groups): low-level operators only, no
 * welding, so it suits an empty destination set.
 */
#include <string.h>
#include "port/ed_port.h"
#include "geom/gops.h"

int ed_g_clone(ed_eset *dst, ed_eset *src, const ed_h *edges, int ne,
               const ed_h *faces, int nf, const ed_h *insts, int ni,
               const ed_m4 *M)
{
    ed_h *vm, *em, *um, l, c0, c, e, v, h, *ce = NULL;
    ed_u8 *rev = NULL;
    int *len = NULL, i, k, j, nl, np, all = edges == NULL;
    int nv = ED_GN(src, ED_GV), nes = ED_GN(src, ED_GE);
    ed_gcurve u;
    ed_plane pl;
    ed_m4 A, B;
    double sc;

    vm = (ed_h *)ed_calloc((size_t)nv + 1, sizeof(ed_h));
    em = (ed_h *)ed_calloc((size_t)nes + 1, sizeof(ed_h));
    um = (ed_h *)ed_calloc((size_t)ED_GN(src, ED_GU) + 1, sizeof(ed_h));

#define VMAP(x) (vm[x] ? vm[x] : (vm[x] = ed_g_mkvert(dst, \
                 ed_m4_point(M, ED_GVP(src, x)->p))))

    /* the edges: given, the outlines of the given faces, or all */
    for (i = 1; i < nes; i++) {
        if (!ed_g_alive(src, ED_GE, (ed_h)i))
            continue;
        k = all;
        for (j = 0; !k && j < ne; j++)
            k = edges[j] == (ed_h)i;
        for (j = 0; !k && j < nf; j++)
            for (l = ED_GFP(src, faces[j])->l; !k && l != 0;
                 l = ED_GLP(src, l)->n) {
                c0 = c = ED_GLP(src, l)->c;
                do {
                    k = ED_GCP(src, c)->e == (ed_h)i;
                    c = ED_GCP(src, c)->n;
                } while (!k && c != c0);
            }
        if (!k)
            continue;
        e = ed_g_mkedge(dst, VMAP(ED_GEP(src, i)->v[0]),
                        VMAP(ED_GEP(src, i)->v[1]));
        em[i] = e;
        ED_GEP(dst, e)->fl = ED_GEP(src, i)->fl;
        if (ED_GEP(src, i)->cu != 0) {
            if (um[ED_GEP(src, i)->cu] == 0) {
                u = *ED_GUP(src, ED_GEP(src, i)->cu);
                if (ed_g_similar(M, &sc)) {
                    u.c = ed_m4_point(M, u.c);
                    u.x = ed_v3_norm(ed_m4_dir(M, u.x));
                    u.n = ed_v3_norm(ed_m4_dir(M, u.n));
                    u.r *= sc;
                    um[ED_GEP(src, i)->cu] = ed_g_mkcurve(dst, &u);
                }
            }
            ED_GEP(dst, e)->cu = um[ED_GEP(src, i)->cu];
        }
    }
    /* the faces */
    for (i = 1; i < ED_GN(src, ED_GF); i++) {
        if (!ed_g_alive(src, ED_GF, (ed_h)i))
            continue;
        k = all;
        for (j = 0; !k && j < nf; j++)
            k = faces[j] == (ed_h)i;
        if (!k)
            continue;
        nl = np = 0;
        for (l = ED_GFP(src, i)->l; l != 0; l = ED_GLP(src, l)->n) {
            nl++;
            np += ed_g_llen(src, l);
        }
        len = (int *)ed_realloc(len, (size_t)nl * sizeof(int));
        ce = (ed_h *)ed_realloc(ce, (size_t)np * sizeof(ed_h));
        rev = (ed_u8 *)ed_realloc(rev, (size_t)np);
        nl = np = 0;
        for (l = ED_GFP(src, i)->l; l != 0; l = ED_GLP(src, l)->n) {
            len[nl++] = ed_g_llen(src, l);
            c0 = c = ED_GLP(src, l)->c;
            do {
                ce[np] = em[ED_GCP(src, c)->e];
                rev[np++] = (ED_GCP(src, c)->fl & ED_C_REV) ? 1 : 0;
                c = ED_GCP(src, c)->n;
            } while (c != c0);
        }
        /* the plane through the moved points, the front kept outside */
        v = vm[ed_g_cfrom(src, ED_GLP(src, ED_GFP(src, i)->l)->c)];
        ed_m4_inv_affine(&A, M);
        pl.n = ED_GFP(src, i)->pl.n;
        pl.n = ed_v3_norm(ed_v3_make(
            A.m[0][0] * pl.n.x + A.m[1][0] * pl.n.y + A.m[2][0] * pl.n.z,
            A.m[0][1] * pl.n.x + A.m[1][1] * pl.n.y + A.m[2][1] * pl.n.z,
            A.m[0][2] * pl.n.x + A.m[1][2] * pl.n.y + A.m[2][2] * pl.n.z));
        pl = ed_plane_make(ED_GVP(dst, v)->p, pl.n);
        e = ed_g_mkface(dst, &pl, nl, len, ce, rev);
        ED_GFP(dst, e)->mat = ED_GFP(src, i)->mat;
        /* a mirror turns the loops: put them back counterclockwise */
        if (ed_v3_dot(ed_v3_cross(ed_m4_dir(M, ed_v3_make(1, 0, 0)),
                                  ed_m4_dir(M, ed_v3_make(0, 1, 0))),
                      ed_m4_dir(M, ed_v3_make(0, 0, 1))) < 0.0) {
            ed_g_flip(dst, e);
            pl.n = ed_v3_scale(ED_GFP(dst, e)->pl.n, -1.0);
            pl.d = -ED_GFP(dst, e)->pl.d;
            ed_g_fplane(dst, e, &pl);
        }
    }
    /* the instances, placed by M as well */
    for (i = all ? 1 : 0; i < (all ? ED_GN(src, ED_GI) : ni); i++) {
        v = all ? (ed_h)i : insts[i];
        if (!ed_g_alive(src, ED_GI, v))
            continue;
        ed_g_instm(src, v, &A);
        ed_m4_mul(&B, M, &A);
        h = ed_g_mkinst(dst, ED_GIP(src, v)->def, &B);
        ED_GIP(dst, h)->tag = ED_GIP(src, v)->tag;
        ED_GIP(dst, h)->mat = ED_GIP(src, v)->mat;
        ED_GIP(dst, h)->fl |= ED_GIP(src, v)->fl & (ED_I_HIDDEN |
                                                    ED_I_LOCKED);
    }
    /* everything: the guides too, and the set's own record */
    for (i = 1; all && i < ED_GN(src, ED_GG); i++)
        if (ed_g_alive(src, ED_GG, (ed_h)i))
            ed_g_mkguide(dst, ed_m4_point(M, ED_GGP(src, i)->p),
                         ed_m4_dir(M, ED_GGP(src, i)->d),
                         ED_GGP(src, i)->fl);
    /* ... and the dimensions, on the copies of their vertices */
    for (i = 1; all && i < ED_GN(src, ED_GX); i++)
        if (ed_g_alive(src, ED_GX, (ed_h)i)) {
            const ed_gdim *x = ED_GXP(src, i);
            ed_h xv[2];
            ed_v3 xp[2], off;

            off = ed_m4_dir(M, x->off);
            if (x->cu != 0) {           /* a radius: of the curve's copy */
                if (um[x->cu] != 0)
                    ed_g_mkdimr(dst, um[x->cu], off,
                                (x->fl & ED_X_DIA) != 0);
                continue;
            }
            for (k = 0; k < 2; k++) {
                xv[k] = x->v[k] != 0 ? vm[x->v[k]] : 0;
                xp[k] = ed_m4_point(M, ed_g_dimend(src, (ed_h)i, k));
            }
            ed_g_mkdim(dst, xv, xp, off);
        }
    if (all && ed_g_def(src) != NULL)
        ed_g_setdef(dst, ed_g_def(src)->name, ed_g_def(src)->fl);
    if (all)
        dst->mesh = src->mesh;
#undef VMAP
    ed_free(vm);
    ed_free(em);
    ed_free(um);
    ed_free(len);
    ed_free(ce);
    ed_free(rev);
    return ED_G_OK;
}
