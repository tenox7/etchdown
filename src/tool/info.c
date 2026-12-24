/*
 * info.c - the Entity Info text (UX_SPEC 11): what the selection is and
 * its sizes, in the model's units.  This is how sizes are checked on
 * screen.  No X: the tray shows the text.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/bbox.h"
#include "geom/solid.h"
#include "doc/material.h"
#include "tool/tool.h"
#include "view/pick.h"

static const char *const deflt[ED_IW_COUNT] = {
    "No selection", "Edge", "Face", "Length", "Area", "Size",
    "Circle", "Arc", "Polygon", "radius", "segments", "Soft", "Smooth",
    "Hidden", "entities", "edges", "faces", "Center", "Group", "groups",
    "Guide", "Guide Point", "guides", "Position", "Solid Group", "Volume",
    "Mass", "Component", "Solid Component", "Definition", "In model",
    "Tag", "Material", "Front", "Back", "Default", "Dimension",
    "dimensions", "Section Plane", "section planes", "Active cut",
    "Diameter", "Radius"
};


static double dens = 1.24;              /* g/cm3: PLA */
static char dname[32] = "PLA";

void ed_info_density(double g_cm3, const char *name)
{
    if (g_cm3 > 0.0)
        dens = g_cm3;
    if (name != NULL)
        ed_strlcpy(dname, name, sizeof dname);
}

static const char *word(const char *const *w, int i)
{
    return w != NULL && w[i] != NULL ? w[i] : deflt[i];
}

/* material mat's name, or the default's */
static const char *mname(ed_model *m, const char *const *w, ed_u32 mat)
{
    return ed_g_matok(&m->s, mat) ? ed_md_mat_name(m, mat) :
           word(w, ED_IW_DEFMAT);
}

static void len(ed_model *m, ed_sbuf *b, double mm)
{
    char t[48];

    ed_vcb_fmt(mm, m->units, m->prec, t, (int)sizeof t);
    ed_sb_add(b, t);
}

static void area(ed_model *m, ed_sbuf *b, double mm2)
{
    double u = ed_unit_mm(m->units);
    const char *n = m->units == ED_UNIT_IN ? "in" :
                    (m->units == ED_UNIT_FT ? "ft" : ed_unit_name(m->units));

    ed_sb_printf(b, "%.*f %s\262", m->prec, mm2 / (u * u), n);
}

void ed_info_volume(ed_model *m, double mm3, ed_sbuf *b)
{
    double u = ed_unit_mm(m->units);
    const char *n = m->units == ED_UNIT_IN ? "in" :
                    (m->units == ED_UNIT_FT ? "ft" : ed_unit_name(m->units));

    ed_sb_printf(b, "%.*f %s\263", m->prec, mm3 / (u * u * u), n);
}

/* The faces' area after M: each face's area vector (A n) through the
   cofactors of M's linear part, which take a normal times an area to
   the transformed one. */
static double set_area(ed_eset *s, const ed_m4 *M)
{
    double a[3][3], c[3][3], sum = 0.0, A;
    ed_v3 n, t;
    int i;

    ed_m4_lin3(M, a);
    c[0][0] = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    c[0][1] = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    c[0][2] = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    c[1][0] = a[0][2] * a[2][1] - a[0][1] * a[2][2];
    c[1][1] = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    c[1][2] = a[0][1] * a[2][0] - a[0][0] * a[2][1];
    c[2][0] = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    c[2][1] = a[0][2] * a[1][0] - a[0][0] * a[1][2];
    c[2][2] = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        A = ed_g_farea(s, (ed_h)i);
        n = ED_GFP(s, i)->pl.n;
        t.x = c[0][0] * n.x + c[0][1] * n.y + c[0][2] * n.z;
        t.y = c[1][0] * n.x + c[1][1] * n.y + c[1][2] * n.z;
        t.z = c[2][0] * n.x + c[2][1] * n.y + c[2][2] * n.z;
        sum += A * ed_v3_len(t);
    }
    return sum;
}

static double det3(const ed_m4 *M)
{
    double a[3][3];

    ed_m4_lin3(M, a);
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
           a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
           a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
}

static void edge(ed_model *m, const char *const *w, ed_sbuf *b, ed_h e)
{
    ed_eset *s = m->as;
    const ed_gedge *g = ED_GEP(s, e);
    const ed_gcurve *u;
    int k;

    ed_sb_printf(b, "%s\n%s: ", word(w, ED_IW_EDGE), word(w, ED_IW_LENGTH));
    len(m, b, ed_v3_dist(ed_g_pos(s, g->v[0]), ed_g_pos(s, g->v[1])));
    ed_sb_add(b, "\n");
    if (g->cu != 0 && ed_g_alive(s, ED_GU, g->cu)) {
        u = ED_GUP(s, g->cu);
        k = u->kind == ED_CU_CIRCLE ? ED_IW_CIRCLE :
            (u->kind == ED_CU_ARC ? ED_IW_ARC : ED_IW_POLYGON);
        ed_sb_printf(b, "%s: %s ", word(w, k), word(w, ED_IW_RADIUS));
        len(m, b, u->r);
        ed_sb_printf(b, ", %d %s\n", u->nseg, word(w, ED_IW_SEGMENTS));
        ed_sb_printf(b, "%s: ", word(w, ED_IW_CENTER));
        len(m, b, u->c.x);
        ed_sb_add(b, ", ");
        len(m, b, u->c.y);
        ed_sb_add(b, ", ");
        len(m, b, u->c.z);
        ed_sb_add(b, "\n");
    }
    if (g->fl & (ED_E_SOFT | ED_E_SMOOTH | ED_E_HIDDEN)) {
        k = 0;
        if (g->fl & ED_E_SOFT)
            ed_sb_printf(b, "%s%s", k++ ? ", " : "", word(w, ED_IW_SOFT));
        if (g->fl & ED_E_SMOOTH)
            ed_sb_printf(b, "%s%s", k++ ? ", " : "", word(w, ED_IW_SMOOTH));
        if (g->fl & ED_E_HIDDEN)
            ed_sb_printf(b, "%s%s", k++ ? ", " : "", word(w, ED_IW_HIDDEN));
        ed_sb_add(b, "\n");
    }
}

void ed_info_text(ed_model *m, const char *const *w, ed_sbuf *b)
{
    ed_eset *s = m->as;
    ed_box bb;
    ed_h one = 0, l, c0, c;
    int i, k, ne = 0, nf = 0, ni = 0, ng = 0, nx = 0, nsp = 0;
    ed_h g = 0, gi = 0, x = 0, sp = 0;
    double a = 0.0;
    ed_sreport r;
    ed_v3 cn[8];
    ed_m4 M;

    ed_sb_clear(b);
    ed_md_sel_prune(m);
    ed_box_clear(&bb);
    for (i = 1; i < ED_GN(s, ED_GE) && i < m->selcap[0]; i++)
        if (ed_md_sel(m, 0, (ed_h)i)) {
            ne++;
            one = (ed_h)i;
            ed_box_add(&bb, ed_g_pos(s, ED_GEP(s, i)->v[0]));
            ed_box_add(&bb, ed_g_pos(s, ED_GEP(s, i)->v[1]));
        }
    for (i = 1; i < ED_GN(s, ED_GF) && i < m->selcap[1]; i++)
        if (ed_md_sel(m, 1, (ed_h)i)) {
            nf++;
            one = (ed_h)i;
            a += ed_g_farea(s, (ed_h)i);
            for (l = ED_GFP(s, i)->l; l != 0; l = ED_GLP(s, l)->n) {
                c0 = c = ED_GLP(s, l)->c;
                do {
                    ed_box_add(&bb, ed_g_pos(s, ed_g_cfrom(s, c)));
                    c = ED_GCP(s, c)->n;
                } while (c != c0);
            }
        }
    for (i = 1; i < ED_GN(s, ED_GI) && i < m->selcap[ED_SK_INST]; i++)
        if (ed_md_sel(m, ED_SK_INST, (ed_h)i) &&
            (int)ED_GIP(s, i)->def < m->nsets) {
            ed_g_instm(s, (ed_h)i, &M);
            if (!ed_set_box(m->sets[ED_GIP(s, i)->def], m->sets, m->nsets,
                            &M, cn))
                continue;
            ni++;
            gi = (ed_h)i;
            for (k = 0; k < 8; k++)
                ed_box_add(&bb, cn[k]);
        }
    for (i = 1; i < ED_GN(s, ED_GG) && i < m->selcap[ED_SK_GUIDE]; i++)
        if (ed_md_sel(m, ED_SK_GUIDE, (ed_h)i)) {
            ng++;
            g = (ed_h)i;
        }
    for (i = 1; i < ED_GN(s, ED_GX) && i < m->selcap[ED_SK_DIM]; i++)
        if (ed_md_sel(m, ED_SK_DIM, (ed_h)i)) {
            nx++;
            x = (ed_h)i;
        }
    for (i = 1; i < ED_GN(s, ED_GS) && i < m->selcap[ED_SK_SECT]; i++)
        if (ed_md_sel(m, ED_SK_SECT, (ed_h)i)) {
            nsp++;
            sp = (ed_h)i;
        }
    if (nsp > 0 && ne + nf + ni + ng + nx == 0) {
        /* section planes only */
        if (nsp > 1)
            ed_sb_printf(b, "%d %s\n", nsp, word(w, ED_IW_SECTS));
        else if (ED_GSP(s, sp)->fl & ED_S_ACTIVE)
            ed_sb_printf(b, "%s\n%s\n", word(w, ED_IW_SECT),
                         word(w, ED_IW_ACTIVE));
        else
            ed_sb_printf(b, "%s\n", word(w, ED_IW_SECT));
        return;
    }
    if (ne + nf + ni + ng + nx == 0) {
        ed_sb_add(b, word(w, ED_IW_NONE));
        return;
    }
    if (ne + nf + ni + ng == 0) {
        /* dimensions only: one's length */
        if (nx > 1) {
            ed_sb_printf(b, "%d %s\n", nx, word(w, ED_IW_DIMS));
        } else {
            ed_sb_printf(b, "%s\n%s: ", word(w, ED_IW_DIM),
                         word(w, ED_GXP(s, x)->cu == 0 ? ED_IW_LENGTH :
                              (ED_GXP(s, x)->fl & ED_X_DIA) ?
                              ED_IW_DIAMETER : ED_IW_DRADIUS));
            len(m, b, ed_v3_dist(ed_m4_point(&m->axf,
                                             ed_g_dimend(s, x, 0)),
                                 ed_m4_point(&m->axf,
                                             ed_g_dimend(s, x, 1))));
            ed_sb_add(b, "\n");
        }
        return;
    }
    if (ne + nf + ni == 0) {
        /* guides only: no size (a guide line never ends) */
        if (nx > 0) {
            ed_sb_printf(b, "%d %s, %d %s\n", ng, word(w, ED_IW_GUIDES),
                         nx, word(w, ED_IW_DIMS));
        } else if (ng > 1) {
            ed_sb_printf(b, "%d %s\n", ng, word(w, ED_IW_GUIDES));
        } else if (ED_GGP(s, g)->fl & ED_D_POINT) {
            ed_v3 p;

            p = ed_m4_point(&m->axf, ED_GGP(s, g)->p);
            ed_sb_printf(b, "%s\n%s: ", word(w, ED_IW_GPOINT),
                         word(w, ED_IW_POS));
            len(m, b, p.x);
            ed_sb_add(b, ", ");
            len(m, b, p.y);
            ed_sb_add(b, ", ");
            len(m, b, p.z);
            ed_sb_add(b, "\n");
        } else {
            ed_sb_printf(b, "%s\n", word(w, ED_IW_GUIDE));
        }
        return;
    }
    if (ni == 1 && ne + nf + ng + nx == 0) {
        /* one group: its size along its own axes; a solid's volume; a
           component's name and how many there are */
        int def = (int)ED_GIP(s, gi)->def;

        ed_g_instm(s, gi, &M);
        ed_set_box(m->sets[def], m->sets, m->nsets, &M, cn);
        ed_sd_check(m->sets[def], &r);
        if (ed_md_is_comp(m, def))
            ed_sb_printf(b, "%s\n%s: %s\n%s: %d\n%s: ",
                         word(w, r.solid ? ED_IW_SOLIDC : ED_IW_COMP),
                         word(w, ED_IW_DEF), ed_md_def_name(m, def),
                         word(w, ED_IW_INMODEL), ed_md_uses(m, def),
                         word(w, ED_IW_SIZE));
        else
            ed_sb_printf(b, "%s\n%s: ", word(w, r.solid ? ED_IW_SOLID :
                                              ED_IW_GROUP),
                         word(w, ED_IW_SIZE));
        len(m, b, ed_v3_dist(cn[0], cn[1]));
        ed_sb_add(b, " x ");
        len(m, b, ed_v3_dist(cn[0], cn[2]));
        ed_sb_add(b, " x ");
        len(m, b, ed_v3_dist(cn[0], cn[4]));
        ed_sb_add(b, "\n");
        if (r.solid) {
            double v = r.vol * fabs(det3(&M));

            ed_sb_printf(b, "%s: ", word(w, ED_IW_VOLUME));
            ed_info_volume(m, v, b);
            ed_sb_printf(b, "\n%s: ", word(w, ED_IW_AREA));
            area(m, b, set_area(m->sets[ED_GIP(s, gi)->def], &M));
            /* mm3 / 1000 = cm3 */
            ed_sb_printf(b, "\n%s: %.*f g (%s)\n", word(w, ED_IW_MASS),
                         m->prec, v / 1000.0 * dens, dname);
        }
        if (ed_g_tagok(&m->s, ED_GIP(s, gi)->tag))
            ed_sb_printf(b, "%s: %s\n", word(w, ED_IW_TAG),
                         ed_md_tag_name(m, ED_GIP(s, gi)->tag));
        if (ed_g_matok(&m->s, ED_GIP(s, gi)->mat))
            ed_sb_printf(b, "%s: %s\n", word(w, ED_IW_MATERIAL),
                         mname(m, w, ED_GIP(s, gi)->mat));
        ed_sd_free(&r);
        return;
    }
    if (ne == 1 && nf == 0 && ni == 0 && ng == 0 && nx == 0) {
        edge(m, w, b, one);
        return;
    }
    if (nf == 1 && ne == 0 && ni == 0 && ng == 0 && nx == 0) {
        ed_sb_printf(b, "%s\n%s: ", word(w, ED_IW_FACE),
                     word(w, ED_IW_AREA));
        area(m, b, a);
        ed_sb_printf(b, "\n%s: %s\n%s: %s\n", word(w, ED_IW_FRONT),
                     mname(m, w, ED_FM_FRONT(ED_GFP(s, one)->mat)),
                     word(w, ED_IW_BACK),
                     mname(m, w, ED_FM_BACK(ED_GFP(s, one)->mat)));
    } else {
        ed_sb_printf(b, "%d %s: %d %s, %d %s", ne + nf + ni + ng + nx,
                     word(w, ED_IW_ENTITIES), ne, word(w, ED_IW_EDGES), nf,
                     word(w, ED_IW_FACES));
        if (ni > 0)
            ed_sb_printf(b, ", %d %s", ni, word(w, ED_IW_GROUPS));
        if (ng > 0)
            ed_sb_printf(b, ", %d %s", ng, word(w, ED_IW_GUIDES));
        if (nx > 0)
            ed_sb_printf(b, ", %d %s", nx, word(w, ED_IW_DIMS));
        ed_sb_add(b, "\n");
        if (nf > 0) {
            ed_sb_printf(b, "%s: ", word(w, ED_IW_AREA));
            area(m, b, a);
            ed_sb_add(b, "\n");
        }
    }
    ed_sb_printf(b, "%s: ", word(w, ED_IW_SIZE));
    len(m, b, bb.hi.x - bb.lo.x);
    ed_sb_add(b, " x ");
    len(m, b, bb.hi.y - bb.lo.y);
    ed_sb_add(b, " x ");
    len(m, b, bb.hi.z - bb.lo.z);
    ed_sb_add(b, "\n");
}
