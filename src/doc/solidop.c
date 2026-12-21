/*
 * solidop.c - Intersect Faces and the Solid Tools (see solidop.h).
 *
 * The groups' geometry is copied into scratch sets in the open
 * context's space, cut and joined there (geom/csg.c); the result goes
 * into a new set, placed with no transform.
 */
#include <string.h>
#include "port/ed_port.h"
#include "geom/csg.h"
#include "geom/solid.h"
#include "doc/solidop.h"

static const char *const op_name[ED_SO_COUNT] = {
    "Union", "Intersect", "Subtract", "Trim", "Split", "Outer Shell"
};

static void say(ed_model *m, const char *why)
{
    ed_strlcpy(m->err, why, sizeof m->err);
}

/* instance i's geometry into a new scratch set s, in the open context */
static void take(ed_model *m, ed_h i, ed_eset *s)
{
    ed_m4 M;

    ed_g_init(s, m->s.tol);
    ed_g_instm(m->as, i, &M);
    ed_g_clone(s, m->sets[ED_GIP(m->as, i)->def], NULL, 0, NULL, 0, NULL,
               0, &M);
}

static int solid_set(ed_eset *s)
{
    ed_sreport r;
    int ok;

    memset(&r, 0, sizeof r);
    ed_sd_check(s, &r);
    ok = r.solid;
    ed_sd_free(&r);
    return ok;
}

int ed_md_is_solid(ed_model *m, ed_h i)
{
    if (!ed_g_alive(m->as, ED_GI, i))
        return 0;
    return solid_set(m->sets[ED_GIP(m->as, i)->def]);
}

/* ---- Intersect Faces ------------------------------------------------- */

static void faces_of(ed_eset *s, ed_hvec *v)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i))
            ed_hv_push(v, (ed_h)i);
}

/* the instances of the open context, selected (sel 1) or not (0), all
   into the scratch set s */
static void groups_into(ed_model *m, int sel, ed_eset *s)
{
    ed_eset t;
    ed_m4 I;
    int i;

    ed_m4_ident(&I);
    for (i = 1; i < ED_GN(m->as, ED_GI); i++) {
        if (!ed_g_alive(m->as, ED_GI, (ed_h)i) ||
            ed_md_sel(m, ED_SK_INST, (ed_h)i) != sel)
            continue;
        take(m, (ed_h)i, &t);
        ed_g_clone(s, &t, NULL, 0, NULL, 0, NULL, 0, &I);
        ed_g_free(&t);
    }
}

int ed_md_intersect(ed_model *m, int with)
{
    ed_eset *as = m->as, G, H;
    ed_hvec sf, af, gf, hf;
    ed_gsegs g;
    ed_gres r;
    int i, rc = ED_G_OK, n = 0;

    memset(&sf, 0, sizeof sf);
    memset(&af, 0, sizeof af);
    memset(&gf, 0, sizeof gf);
    memset(&hf, 0, sizeof hf);
    memset(&g, 0, sizeof g);
    ed_md_sel_prune(m);
    for (i = 1; i < ED_GN(as, ED_GF); i++)
        if (ed_g_alive(as, ED_GF, (ed_h)i) &&
            ed_md_sel(m, ED_SK_FACE, (ed_h)i))
            ed_hv_push(&sf, (ed_h)i);
    ed_g_init(&G, as->tol);             /* the selected groups */
    ed_g_init(&H, as->tol);             /* the others (with the model) */
    groups_into(m, 1, &G);
    faces_of(&G, &gf);
    if (with == ED_IX_SEL) {
        ed_g_cuts(as, sf.a, sf.n, as, sf.a, sf.n, &g);
        ed_g_cuts(as, sf.a, sf.n, &G, gf.a, gf.n, &g);
        ed_g_cuts(&G, gf.a, gf.n, &G, gf.a, gf.n, &g);
    } else {
        faces_of(as, &af);
        ed_g_cuts(as, sf.a, sf.n, as, af.a, af.n, &g);
        ed_g_cuts(&G, gf.a, gf.n, as, af.a, af.n, &g);
        if (with == ED_IX_MODEL) {
            groups_into(m, 0, &H);
            faces_of(&H, &hf);
            ed_g_cuts(as, sf.a, sf.n, &H, hf.a, hf.n, &g);
            ed_g_cuts(&G, gf.a, gf.n, &H, hf.a, hf.n, &g);
        }
    }
    /* crossings only: faces in one plane are not cut */
    ed_md_begin(m, "Intersect Faces");
    for (i = 0; i < g.n && rc == ED_G_OK; i++) {
        if (g.s[i].to != 3)
            continue;
        rc = ed_g_line(as, g.s[i].a, g.s[i].b, NULL, &r);
        if (rc == ED_G_OK)
            n++;
        else if (rc == ED_G_SHORT)
            rc = ED_G_OK;
    }
    ed_gs_free(&g);
    ed_g_free(&G);
    ed_g_free(&H);
    ed_hv_free(&sf);
    ed_hv_free(&af);
    ed_hv_free(&gf);
    ed_hv_free(&hf);
    if (rc == ED_G_FAIL) {
        say(m, ed_g_why);
        ed_md_abort(m);
        return rc;
    }
    if (n == 0) {
        say(m, "No faces cross there.");
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* ---- the Solid Tools ------------------------------------------------- */

/* the scratch result r as a new group of the open context, selected */
static int place(ed_model *m, ed_eset *r)
{
    ed_m4 I;
    ed_h h;
    int k;

    if (ed_g_count(r, ED_GF) == 0)
        return 0;
    if (!solid_set(r)) {
        say(m, "The result would not be a solid.");
        return -1;
    }
    k = ed_md_newset(m);
    ed_m4_ident(&I);
    ed_g_clone(m->sets[k], r, NULL, 0, NULL, 0, NULL, 0, &I);
    h = ed_g_mkinst(m->as, (ed_u32)k, &I);
    ed_md_sel_set(m, ED_SK_INST, h, ED_SEL_ADD);
    return 1;
}

/* Outer Shell: the hollows of scratch r, and what is in them, go.
   (A hollow is a shell inside another shell: ed_sd_inner.) */
static int outer(ed_eset *r)
{
    ed_hvec ev;
    int rc = ED_G_OK;

    memset(&ev, 0, sizeof ev);
    if (ed_sd_inner(r, &ev) > 0 &&
        ed_g_erase(r, ev.a, ev.n, NULL) == ED_G_FAIL)
        rc = ED_G_FAIL;
    ed_hv_free(&ev);
    return rc;
}

/* one Boolean operation of scratch sets a and b into a new scratch r;
   ED_G_* */
static int boolop(ed_eset *r, ed_eset *a, ed_eset *b, int op, double tol)
{
    ed_g_init(r, tol);
    return ed_g_bool(r, a, b, op);
}

int ed_md_solid(ed_model *m, int op, ed_h a, ed_h b)
{
    static const int ops[3] = {
        ED_BOOL_SUBTRACT, ED_BOOL_SUBTRACT, ED_BOOL_INTERSECT
    };
    ed_eset A, B, R;
    double tol = m->s.tol;
    int rc = ED_G_OK, k, made = 0, p, shell = op == ED_SO_SHELL;

    m->err[0] = '\0';
    if (op < 0 || op >= ED_SO_COUNT || a == b ||
        !ed_md_is_solid(m, a) || !ed_md_is_solid(m, b)) {
        say(m, "Pick two solid groups.");
        return ED_G_FAIL;
    }
    take(m, a, &A);
    take(m, b, &B);
    ed_md_begin(m, op_name[op]);
    if (shell)
        op = ED_SO_UNION;
    ed_md_sel_clear(m);
    for (k = 0; k < (op == ED_SO_SPLIT ? 3 : 1) && rc != ED_G_FAIL; k++) {
        if (op == ED_SO_SPLIT)
            rc = k == 0 ? boolop(&R, &B, &A, ops[k], tol) :
                 boolop(&R, &A, &B, ops[k], tol);
        else
            rc = boolop(&R, &A, &B, op == ED_SO_UNION ? ED_BOOL_UNION :
                        op == ED_SO_INTERSECT ? ED_BOOL_INTERSECT :
                        ED_BOOL_SUBTRACT, tol);
        if (rc == ED_G_OK && shell)
            rc = outer(&R);
        if (rc == ED_G_OK) {
            p = place(m, &R);
            if (p < 0)
                rc = ED_G_FAIL;
            made += p > 0;
        } else if (rc == ED_G_FAIL) {
            say(m, ed_g_why);
        }
        ed_g_free(&R);
    }
    ed_g_free(&A);
    ed_g_free(&B);
    if (rc == ED_G_FAIL || made == 0) {
        if (rc != ED_G_FAIL)
            say(m, "The result would be empty.");
        ed_md_abort(m);
        return rc == ED_G_FAIL ? ED_G_FAIL : ED_G_SHORT;
    }
    if (op != ED_SO_TRIM)
        ed_g_kinst(m->as, a);
    ed_g_kinst(m->as, b);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_solid_sel(ed_model *m, int op)
{
    ed_hvec gi;
    ed_eset A, B, R;
    int i, rc = ED_G_OK, bop;

    m->err[0] = '\0';
    memset(&gi, 0, sizeof gi);
    ed_md_sel_prune(m);
    for (i = 1; i < ED_GN(m->as, ED_GI); i++)
        if (ed_g_alive(m->as, ED_GI, (ed_h)i) &&
            ed_md_sel(m, ED_SK_INST, (ed_h)i))
            ed_hv_push(&gi, (ed_h)i);
    for (i = 0; i < gi.n && rc == ED_G_OK; i++)
        if (!ed_md_is_solid(m, gi.a[i]))
            rc = ED_G_FAIL;
    if (gi.n < 2 || rc != ED_G_OK ||
        (op != ED_SO_UNION && op != ED_SO_INTERSECT && op != ED_SO_SHELL)) {
        ed_hv_free(&gi);
        say(m, "Select two or more solid groups.");
        return ED_G_FAIL;
    }
    bop = op == ED_SO_INTERSECT ? ED_BOOL_INTERSECT : ED_BOOL_UNION;
    take(m, gi.a[0], &A);
    for (i = 1; i < gi.n && rc == ED_G_OK; i++) {
        take(m, gi.a[i], &B);
        rc = boolop(&R, &A, &B, bop, m->s.tol);
        ed_g_free(&A);
        ed_g_free(&B);
        A = R;
    }
    if (rc == ED_G_OK && op == ED_SO_SHELL)
        rc = outer(&A);
    ed_md_begin(m, op_name[op]);
    ed_md_sel_clear(m);
    if (rc == ED_G_OK) {
        i = place(m, &A);
        rc = i > 0 ? ED_G_OK : i < 0 ? ED_G_FAIL : ED_G_SHORT;
    } else if (rc == ED_G_FAIL) {
        say(m, ed_g_why);
    }
    ed_g_free(&A);
    if (rc != ED_G_OK) {
        if (rc == ED_G_SHORT)
            say(m, "The result would be empty.");
        ed_md_abort(m);
        ed_hv_free(&gi);
        return rc;
    }
    for (i = 0; i < gi.n; i++)
        ed_g_kinst(m->as, gi.a[i]);
    ed_hv_free(&gi);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}
