/*
 * xform.c - Move, Rotate and Scale of loose geometry (ARCHITECTURE 4.6
 * transform), and copies of it.
 *
 * Transform moves the given vertices; every face through a moved
 * vertex gets its plane again from its new outline.  A face that would
 * no longer be flat is refused (auto-fold comes later).  A curve keeps
 * its data only when all its edges moved and the transform keeps shapes
 * (no stretching); else its edges become plain edges.
 *
 * Copy draws the given edges again at their transformed places with
 * sticky lines, so face finding makes the copied faces; a face it makes
 * that was not a face in the original goes, and each copied face looks
 * the way the original did.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)
#define GU(h) ED_GUP(s, h)

/* Does M keep shapes (a rotation, a mirror and one scale)?  *k gets
   the scale. */
int ed_g_similar(const ed_m4 *M, double *k)
{
    ed_v3 a = ed_m4_dir(M, ed_v3_make(1, 0, 0));
    ed_v3 b = ed_m4_dir(M, ed_v3_make(0, 1, 0));
    ed_v3 c = ed_m4_dir(M, ed_v3_make(0, 0, 1));
    double la = ed_v3_len(a), lb = ed_v3_len(b), lc = ed_v3_len(c);

    *k = la;
    return la > 0.0 && fabs(la - lb) <= 1e-9 * la &&
           fabs(la - lc) <= 1e-9 * la &&
           fabs(ed_v3_dot(a, b)) <= 1e-9 * la * la &&
           fabs(ed_v3_dot(a, c)) <= 1e-9 * la * la &&
           fabs(ed_v3_dot(b, c)) <= 1e-9 * la * la;
}

/* the curve u after M; 0 if M bends it */
static int curve_xf(const ed_m4 *M, ed_gcurve *u)
{
    double k;
    ed_v3 x, y;

    if (!ed_g_similar(M, &k))
        return 0;
    y = ed_v3_cross(u->n, u->x);
    u->c = ed_m4_point(M, u->c);
    x = ed_v3_norm(ed_m4_dir(M, u->x));
    y = ed_v3_norm(ed_m4_dir(M, y));
    u->x = x;
    u->n = ed_v3_cross(x, y);           /* a mirror turns the normal */
    u->r *= k;
    return 1;
}

/* A face's plane from its outer loop (Newell, through the centroid);
   0 if a vertex of any loop lies off it. */
static int replane(ed_eset *s, ed_h f, ed_plane *pl)
{
    ed_h l, c0, c;
    ed_v3 n = ed_v3_make(0, 0, 0), o, cen = ed_v3_make(0, 0, 0), a, b;
    int k = 0;

    c0 = c = GL(GF(f)->l)->c;
    o = GV(ed_g_cfrom(s, c0))->p;
    do {
        a = ed_v3_sub(GV(ed_g_cfrom(s, c))->p, o);
        b = ed_v3_sub(GV(ed_g_cto(s, c))->p, o);
        n = ed_v3_add(n, ed_v3_cross(a, b));
        cen = ed_v3_add(cen, GV(ed_g_cfrom(s, c))->p);
        k++;
        c = GC(c)->n;
    } while (c != c0);
    if (ed_v3_len(n) <= 0.0)
        return 0;
    *pl = ed_plane_make(ed_v3_scale(cen, 1.0 / k), ed_v3_norm(n));
    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            if (fabs(ed_plane_dist(pl, GV(ed_g_cfrom(s, c))->p)) >=
                0.5 * s->tol)
                return 0;
            c = GC(c)->n;
        } while (c != c0);
    }
    return 1;
}

int ed_g_transform(ed_eset *s, const ed_h *verts, int nv, const ed_m4 *M)
{
    ed_u8 *mk, *fk;
    ed_hvec faces, curves, dv;
    ed_h v, e0, e, c0, c, f, cu;
    ed_plane pl;
    ed_gcurve u;
    const ed_gdim *x;
    int i, ok = 1, all, n = ED_GN(s, ED_GV);

    mk = (ed_u8 *)ed_calloc((size_t)n + 1, 1);
    memset(&faces, 0, sizeof faces);
    memset(&curves, 0, sizeof curves);
    memset(&dv, 0, sizeof dv);
    for (i = 0; i < nv; i++)
        if (ed_g_alive(s, ED_GV, verts[i]))
            mk[verts[i]] = 1;
    /* auto-fold: faces that would bend get fold lines first */
    if (ed_g_fold(s, mk, M, &dv) != ED_G_OK) {
        ed_free(mk);
        ed_hv_free(&dv);
        return ED_G_FAIL;
    }
    fk = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GF) + 1, 1);
    /* the faces and curves at the moved vertices */
    for (v = 1; (int)v < n; v++) {
        if (!mk[v] || (e0 = GV(v)->e) == 0)
            continue;
        e = e0;
        do {
            if ((cu = GE(e)->cu) != 0 && !ed_hv_has(&curves, cu))
                ed_hv_push(&curves, cu);
            if ((c0 = GE(e)->c) != 0) {
                c = c0;
                do {
                    f = ed_g_cface(s, c);
                    if (!fk[f]) {
                        fk[f] = 1;
                        ed_hv_push(&faces, f);
                    }
                    c = GC(c)->rn;
                } while (c != c0);
            }
            e = ed_g_dnext(s, e, v);
        } while (e != e0);
    }
    /* curves: moved whole and kept in shape, or plain edges from now */
    for (i = 0; i < curves.n; i++) {
        cu = curves.a[i];
        all = 1;
        for (e = 1; (int)e < ED_GN(s, ED_GE); e++)
            if (ed_g_alive(s, ED_GE, e) && GE(e)->cu == cu &&
                (!mk[GE(e)->v[0]] || !mk[GE(e)->v[1]]))
                all = 0;
        u = *GU(cu);
        if (all && curve_xf(M, &u)) {
            ed_g_setcurve(s, cu, &u);
        } else {
            for (e = 1; (int)e < ED_GN(s, ED_GE); e++)
                if (ed_g_alive(s, ED_GE, e) && GE(e)->cu == cu)
                    ed_g_ecurve(s, e, 0);
        }
    }
    for (v = 1; (int)v < n; v++)
        if (mk[v])
            ed_g_vmove(s, v, ed_m4_point(M, GV(v)->p));
    /* a dimension between two of them: its line turns along */
    for (i = 1; s->p[ED_GX].live > 0 && i < ED_GN(s, ED_GX); i++) {
        x = ED_GXP(s, i);
        if (!ed_g_alive(s, ED_GX, (ed_h)i) || x->v[0] == 0 ||
            x->v[1] == 0 || (int)x->v[0] >= n || (int)x->v[1] >= n ||
            !mk[x->v[0]] || !mk[x->v[1]])
            continue;
        ed_g_touch(s, ED_GX, (ed_h)i);
        ED_GXP(s, i)->off = ed_m4_dir(M, x->off);
    }
    for (i = 0; i < faces.n && ok; i++) {
        if (replane(s, faces.a[i], &pl))
            ed_g_fplane(s, faces.a[i], &pl);
        else
            ok = 0;
    }
    if (!ok)
        ed_g_why = "a face would bend: move it differently";
    else if (dv.n > 0 && ed_g_unfold(s, &dv) != ED_G_OK)
        ok = 0;                 /* fold lines between coplanar pieces go */
    ed_free(mk);
    ed_free(fk);
    ed_hv_free(&faces);
    ed_hv_free(&curves);
    ed_hv_free(&dv);
    return ok ? ED_G_OK : ED_G_FAIL;
}

/* ---- copies ------------------------------------------------------------ */

int ed_g_copy(ed_eset *s, const ed_h *edges, int ne, const ed_h *faces,
              int nf, const ed_m4 *M, const ed_gopt *o)
{
    return ed_g_paste(s, s, edges, ne, faces, nf, M, o);
}

int ed_g_paste(ed_eset *s, ed_eset *src, const ed_h *edges, int ne,
               const ed_h *faces, int nf, const ed_m4 *M, const ed_gopt *o)
{
    ed_hvec es, ev, cfrom, cto, made;
    ed_h e, f, l, c0, c, g, cu, *was = NULL;
    ed_gres r;
    ed_gcurve u;
    ed_m4 inv;
    ed_v3 q, nrm;
    int i, j, k, rc = ED_G_OK, nf0, keep;

    memset(&es, 0, sizeof es);
    memset(&ev, 0, sizeof ev);
    memset(&cfrom, 0, sizeof cfrom);
    memset(&cto, 0, sizeof cto);
    memset(&made, 0, sizeof made);
    if (!ed_m4_inv_affine(&inv, M)) {
        ed_g_why = "the copy would be flat";
        return ED_G_FAIL;
    }
    for (i = 0; i < ne; i++)
        if (ed_g_alive(src, ED_GE, edges[i]) && !ed_hv_has(&es, edges[i]))
            ed_hv_push(&es, edges[i]);
    for (i = 0; i < nf; i++) {
        if (!ed_g_alive(src, ED_GF, faces[i]))
            continue;
        for (l = ED_GFP(src, faces[i])->l; l != 0; l = ED_GLP(src, l)->n) {
            c0 = c = ED_GLP(src, l)->c;
            do {
                if (!ed_hv_has(&es, ED_GCP(src, c)->e))
                    ed_hv_push(&es, ED_GCP(src, c)->e);
                c = ED_GCP(src, c)->n;
            } while (c != c0);
        }
    }
    /* the faces before: what is new afterwards was made by the copy */
    nf0 = ED_GN(s, ED_GF);
    was = (ed_h *)ed_calloc((size_t)nf0 + 1, sizeof(ed_h));
    for (i = 1; i < nf0; i++)
        was[i] = ed_g_alive(s, ED_GF, (ed_h)i);
    /* keep the originals' data: the lines below may split them */
    for (i = 0; i < es.n && rc == ED_G_OK; i++) {
        e = es.a[i];
        if (!ed_g_alive(src, ED_GE, e))
            continue;
        ev.n = 0;
        cu = ED_GEP(src, e)->cu;
        k = (int)ED_GEP(src, e)->fl & (ED_E_SOFT | ED_E_SMOOTH |
                                        ED_E_HIDDEN);
        rc = ed_g_line2(s, ed_m4_point(M, ED_GVP(src,
                                                 ED_GEP(src, e)->v[0])->p),
                        ed_m4_point(M, ED_GVP(src,
                                              ED_GEP(src, e)->v[1])->p),
                        o, &r, &ev);
        if (rc == ED_G_FAIL)
            break;
        rc = ED_G_OK;
        g = 0;
        if (cu != 0) {
            for (j = 0; j < cfrom.n && cfrom.a[j] != cu; j++)
                ;
            if (j == cfrom.n) {
                u = *ED_GUP(src, cu);
                ed_hv_push(&cfrom, cu);
                ed_hv_push(&cto, curve_xf(M, &u) ? ed_g_mkcurve(s, &u) : 0);
            }
            g = cto.a[j];
        }
        for (j = 0; j < ev.n; j++) {
            if (g != 0)
                ed_g_ecurve(s, ev.a[j], g);
            if (k != 0)
                ed_g_eflags(s, ev.a[j], (ed_u32)k, 0);
        }
    }
    if (rc != ED_G_OK)
        goto out;
    /* the new faces: a copy of an original face, turned like it; or not
       a face in the original: gone */
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        f = (ed_h)i;
        if (!ed_g_alive(s, ED_GF, f) || (i < nf0 && was[i]))
            continue;
        if (!ed_g_fsample(s, f, &q))
            continue;
        q = ed_m4_point(&inv, q);
        keep = 0;
        for (j = 0; j < nf && !keep; j++) {
            g = faces[j];
            if (!ed_g_alive(src, ED_GF, g) ||
                fabs(ed_plane_dist(&ED_GFP(src, g)->pl, q)) >= s->tol ||
                !ed_g_fhas(src, g, q))
                continue;
            keep = 1;
            /* the original's normal, carried by M: the outside stays
               outside (inverse transpose) */
            nrm = ED_GFP(src, g)->pl.n;
            nrm = ed_v3_make(
                inv.m[0][0] * nrm.x + inv.m[1][0] * nrm.y + inv.m[2][0] * nrm.z,
                inv.m[0][1] * nrm.x + inv.m[1][1] * nrm.y + inv.m[2][1] * nrm.z,
                inv.m[0][2] * nrm.x + inv.m[1][2] * nrm.y + inv.m[2][2] * nrm.z);
            if (ed_v3_dot(nrm, GF(f)->pl.n) < 0.0)
                ed_g_flip(s, f);
            GF(f)->mat = ED_GFP(src, g)->mat;
        }
        if (!keep)
            ed_hv_push(&made, f);
    }
    ed_g_kfaces(s, made.a, made.n);
    ed_g_curve_gc(s);
out:
    ed_free(was);
    ed_hv_free(&es);
    ed_hv_free(&ev);
    ed_hv_free(&cfrom);
    ed_hv_free(&cto);
    ed_hv_free(&made);
    return rc;
}
