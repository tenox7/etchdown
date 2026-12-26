/*
 * inspect.c - Window > Solid Check (UX_SPEC 11).  It checks the
 * selected group, or else the open context, and lists what keeps it
 * from being a solid (geom/solid.h).  A click on an issue selects its
 * edges or faces (and opens the group, to show them); Zoom brings them
 * into view; Fix and Fix All mend what can be mended (ed_md_fix), each
 * as one undo step.  The list is checked again a moment after the model
 * changes, not on every change.
 */
#include <string.h>
#include <math.h>
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include "port/ed_port.h"
#include "geom/solid.h"
#include "view/pick.h"
#include "ui/app.h"
#include "ui/viewport.h"

#define RES(a, k) ((a)->res.sw[k])
#define LATER_MS  250

static Widget dlg, lbl, list, b_fix, b_all, b_zoom;
static ed_sreport rep;
static int have;                /* rep holds a check */
static int tset = -1;           /* the set it checked */
static ed_h tinst;              /* the selected group checked, or 0 */
static long tstate;             /* the model's undo state then */
static int pick = -1;           /* the issue shown */
static int busy;                /* the inspector changes the model */
static char note[300];          /* what the last Fix did */
static int keep_note;           /* the next check keeps it */
static XtIntervalId later;

static double det3(const ed_m4 *M)
{
    double a[3][3];

    ed_m4_lin3(M, a);
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
           a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
           a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
}

/* the set to check: the one selected group's, else the open one's */
static int target(ed_model *m, ed_h *inst)
{
    ed_eset *s = m->as;
    int i;
    ed_u32 d;

    *inst = 0;
    ed_md_sel_prune(m);
    if (m->nsel == 1)
        for (i = 1; i < ED_GN(s, ED_GI) && i < m->selcap[ED_SK_INST]; i++)
            if (ed_md_sel(m, ED_SK_INST, (ed_h)i)) {
                d = ED_GIP(s, i)->def;
                if ((int)d > 0 && (int)d < m->nsets) {
                    *inst = (ed_h)i;
                    return (int)d;
                }
            }
    return m->asid;
}

/* what it checked, by path, and the answer */
static void label(ed_app *a)
{
    ed_model *m = &a->model;
    char path[400], *t;
    ed_sbuf b;
    ed_m4 M;
    XmString xs;
    Arg args[1];
    int k, fixable = 0;
    ed_h inst;

    ed_sb_init(&b);
    ed_md_path_text(m, a->res.path_model, a->res.path_group,
                    a->res.path_sep, path, sizeof path);
    ed_sb_add(&b, path[0] != '\0' ? path : a->res.path_model);
    target(m, &inst);
    if (inst != 0)
        ed_sb_printf(&b, "%s%s", a->res.path_sep, a->res.path_group);
    ed_sb_add(&b, "\n");
    if (rep.solid) {
        ed_sbuf v;

        if (inst != 0)
            ed_g_instm(m->as, inst, &M);
        else
            M = m->axf;
        ed_sb_init(&v);
        ed_info_volume(m, rep.vol * fabs(det3(&M)), &v);
        ed_sb_printf(&b, RES(a, ED_SW_SOLID), v.s);
        ed_sb_free(&v);
    } else if (rep.faces == 0) {
        ed_sb_add(&b, RES(a, ED_SW_EMPTY));
    } else {
        ed_sb_printf(&b, RES(a, rep.n == 1 ? ED_SW_NOT1 : ED_SW_NOT), rep.n);
    }
    if (note[0] != '\0')
        ed_sb_printf(&b, "\n%s", note);
    t = b.s;
    xs = ed_ui_xmstr(lbl, t);
    XtSetArg(args[0], XmNlabelString, xs);
    XtSetValues(lbl, args, 1);
    XmStringFree(xs);
    ed_sb_free(&b);
    for (k = 0; k < rep.n; k++)
        fixable |= ED_SI_FIXABLE(rep.is[k].kind);
    XtSetSensitive(b_all, fixable);
    XtSetSensitive(b_fix, pick >= 0 && pick < rep.n &&
                   ED_SI_FIXABLE(rep.is[pick].kind));
    XtSetSensitive(b_zoom, pick >= 0 && pick < rep.n);
}

/* check again if the model or the target changed */
static void update(ed_app *a)
{
    ed_model *m = &a->model;
    ed_h inst;
    int k, i;
    XmString xs;
    char line[200];

    if (dlg == NULL || !XtIsManaged(dlg) || m->un.open)
        return;
    k = target(m, &inst);
    if (have && k == tset && ed_un_state(&m->un) == tstate &&
        (inst == tinst || inst == 0)) {
        label(a);               /* the same set: an issue was shown */
        return;
    }
    if (have)
        ed_sd_free(&rep);
    ed_sd_check(m->sets[k], &rep);
    have = 1;
    tset = k;
    tinst = inst;
    tstate = ed_un_state(&m->un);
    pick = -1;
    if (!keep_note)
        note[0] = '\0';
    keep_note = 0;
    XmListDeleteAllItems(list);
    for (i = 0; i < rep.n; i++) {
        ed_snprintf(line, sizeof line, RES(a, rep.is[i].kind), rep.is[i].n);
        xs = XmStringCreateLocalized(line);
        XmListAddItemUnselected(list, xs, 0);
        XmStringFree(xs);
    }
    label(a);
}

static void later_cb(XtPointer client, XtIntervalId *id)
{
    ED_UNUSED(id);
    later = 0;
    update((ed_app *)client);
}

static void model_cb(void *ctx, int what)
{
    ed_app *a = (ed_app *)ctx;

    ED_UNUSED(what);
    if (busy || dlg == NULL || !XtIsManaged(dlg) || later != 0)
        return;
    later = XtAppAddTimeOut(a->ctx, LATER_MS, later_cb, (XtPointer)a);
}

/* open the group checked, so its entities can be shown and fixed */
static int open_target(ed_app *a)
{
    ed_model *m = &a->model;

    if (m->asid == tset)
        return 1;
    if (tinst == 0 || !ed_g_alive(m->as, ED_GI, tinst))
        return 0;
    ed_vp_cancel(a->vp);
    ed_md_enter(m, tinst);
    return m->asid == tset;
}

static void show(ed_app *a, int i)
{
    ed_model *m = &a->model;
    const ed_sissue *is = &rep.is[i];
    int j, sk, kind;
    ed_h h;

    busy = 1;
    note[0] = '\0';
    pick = i;
    if (open_target(a)) {
        sk = ED_SI_ON_EDGES(is->kind) ? ED_SK_EDGE :
             (ED_SI_ON_FACES(is->kind) ? ED_SK_FACE : ED_SK_INST);
        kind = sk == ED_SK_EDGE ? ED_GE : (sk == ED_SK_FACE ? ED_GF : ED_GI);
        ed_md_sel_clear(m);
        for (j = 0; j < is->n; j++) {
            h = rep.hs.a[is->first + j];
            if (ed_g_alive(m->as, kind, h))
                ed_md_sel_set(m, sk, h, ED_SEL_ADD);
        }
        ed_md_changed(m, ED_MD_SEL);
    }
    ed_md_notify(m);
    ed_vp_changed(a->vp);
    busy = 0;
    label(a);
}

static void zoom(ed_app *a)
{
    ed_model *m = &a->model;
    const ed_sissue *is;
    ed_eset *s;
    ed_v3 *p;
    ed_m4 M, I;
    ed_h h, c, c0;
    int j, n = 0, cap;

    if (pick < 0 || pick >= rep.n || tset >= m->nsets)
        return;
    is = &rep.is[pick];
    s = m->sets[tset];
    if (m->asid == tset)
        M = m->axf;
    else if (tinst != 0 && ed_g_alive(m->as, ED_GI, tinst)) {
        ed_g_instm(m->as, tinst, &I);
        ed_m4_mul(&M, &m->axf, &I);
    } else
        return;
    cap = 64;
    p = (ed_v3 *)ed_malloc((size_t)cap * sizeof(ed_v3));
    for (j = 0; j < is->n; j++) {
        h = rep.hs.a[is->first + j];
        if (ED_SI_ON_EDGES(is->kind) && ed_g_alive(s, ED_GE, h)) {
            if (n + 2 > cap)
                p = (ed_v3 *)ed_realloc(p, (size_t)(cap *= 2) *
                                        sizeof(ed_v3));
            p[n++] = ed_m4_point(&M, ed_g_pos(s, ED_GEP(s, h)->v[0]));
            p[n++] = ed_m4_point(&M, ed_g_pos(s, ED_GEP(s, h)->v[1]));
        } else if (ED_SI_ON_FACES(is->kind) && ed_g_alive(s, ED_GF, h)) {
            c0 = c = ED_GLP(s, ED_GFP(s, h)->l)->c;
            do {
                if (n + 1 > cap)
                    p = (ed_v3 *)ed_realloc(p, (size_t)(cap *= 2) *
                                            sizeof(ed_v3));
                p[n++] = ed_m4_point(&M, ed_g_pos(s, ed_g_cfrom(s, c)));
                c = ED_GCP(s, c)->n;
            } while (c != c0);
        } else if (is->kind == ED_SI_GROUP && ed_g_alive(s, ED_GI, h) &&
                   (int)ED_GIP(s, h)->def < m->nsets) {
            ed_v3 cn[8];
            ed_m4 A, B;
            int k;

            ed_g_instm(s, h, &A);
            ed_m4_mul(&B, &M, &A);
            if (n + 8 > cap)
                p = (ed_v3 *)ed_realloc(p, (size_t)(cap *= 2) *
                                        sizeof(ed_v3));
            if (ed_set_box(m->sets[ED_GIP(s, h)->def], m->sets, m->nsets,
                           &B, cn))
                for (k = 0; k < 8; k++)
                    p[n++] = cn[k];
        }
    }
    if (n > 0)
        ed_vp_zoom_to(a->vp, p, n);
    ed_free(p);
}

static void fix(ed_app *a, int all)
{
    ed_model *m = &a->model;
    int n, kind = pick >= 0 && pick < rep.n ? rep.is[pick].kind : -1;
    char num[32];

    if (!all && kind < 0)
        return;
    busy = 1;
    ed_vp_cancel(a->vp);
    n = tset < m->nsets ? ed_md_fix(m, tset, all ? -1 : pick) : 0;
    if (n > 0) {
        ed_snprintf(num, sizeof num, "%d", n);
        ed_snprintf(note, sizeof note, RES(a, ED_SW_FIXED), num);
    } else if (m->err[0] != '\0') {
        ed_snprintf(note, sizeof note, RES(a, ED_SW_REFUSED), m->err);
        m->err[0] = '\0';
    } else if (!all && kind == ED_SI_HOLE) {
        ed_strlcpy(note, RES(a, ED_SW_CANT_HOLE), sizeof note);
    } else if (!all && kind == ED_SI_SHARED) {
        ed_strlcpy(note, RES(a, ED_SW_CANT_SHARED), sizeof note);
    } else if (!all && kind == ED_SI_GROUP) {
        ed_strlcpy(note, RES(a, ED_SW_CANT_GROUP), sizeof note);
    } else if (!all && kind == ED_SI_TWIST) {
        ed_strlcpy(note, RES(a, ED_SW_CANT_TWIST), sizeof note);
    } else if (!all && kind == ED_SI_CROSS) {
        ed_strlcpy(note, RES(a, ED_SW_CANT_CROSS), sizeof note);
    } else {
        ed_strlcpy(note, RES(a, ED_SW_NOFIX), sizeof note);
    }
    ed_md_notify(m);
    ed_vp_changed(a->vp);
    busy = 0;
    keep_note = 1;
    update(a);
    keep_note = 0;
}

static void list_cb(Widget w, XtPointer client, XtPointer call)
{
    XmListCallbackStruct *cb = (XmListCallbackStruct *)call;

    ED_UNUSED(w);
    if (cb->item_position >= 1 && cb->item_position <= rep.n)
        show((ed_app *)client, cb->item_position - 1);
}

static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;

    ED_UNUSED(call);
    if (w == b_fix)
        fix(a, 0);
    else if (w == b_all)
        fix(a, 1);
    else if (w == b_zoom)
        zoom(a);
    else
        XtUnmanageChild(dlg);
}

static Widget button(Widget parent, const char *name, ed_app *a)
{
    Widget b = XmCreatePushButton(parent, (char *)name, NULL, 0);

    XtAddCallback(b, XmNactivateCallback, button_cb, (XtPointer)a);
    XtManageChild(b);
    return b;
}

void ed_inspector(ed_app *a)
{
    Arg args[10];
    Widget row;
    int n;

    if (dlg == NULL) {
        n = 0;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        XtSetArg(args[n], XmNnoResize, False); n++;
        dlg = XmCreateFormDialog(a->top, "solidCheck", args, n);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNalignment, XmALIGNMENT_BEGINNING); n++;
        lbl = XmCreateLabel(dlg, "inspectText", args, n);
        XtManageChild(lbl);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        row = XmCreateRowColumn(dlg, "inspectButtons", args, n);
        b_fix = button(row, "fix", a);
        b_all = button(row, "fixAll", a);
        b_zoom = button(row, "zoom", a);
        button(row, "close", a);
        XtManageChild(row);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNtopWidget, lbl); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, row); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
        list = XmCreateScrolledList(dlg, "inspectList", args, n);
        XtAddCallback(list, XmNbrowseSelectionCallback, list_cb,
                      (XtPointer)a);
        XtManageChild(list);
        ed_md_watch(&a->model, model_cb, a);
    }
    if (XtIsManaged(dlg)) {
        XtUnmanageChild(dlg);
    } else {
        have = 0;
        if (rep.is != NULL || rep.hs.a != NULL)
            ed_sd_free(&rep);
        note[0] = '\0';
        ed_app_panel_size(a, dlg, 0);
        XtManageChild(dlg);
        update(a);
    }
}

int ed_inspector_shown(ed_app *a)
{
    ED_UNUSED(a);
    return dlg != NULL && XtIsManaged(dlg);
}
