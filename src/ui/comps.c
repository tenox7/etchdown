/*
 * comps.c - Window > Components (UX_SPEC 11): the component definitions
 * the model uses, each with how many there are.  Pick one to rename it
 * (type, then Enter or Rename), select its copies in the open context,
 * or place a new copy (the Paste tool holds it).  The list is made
 * again a moment after the model changes.
 */
#include <stdlib.h>
#include <string.h>
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/TextF.h>
#include "port/ed_port.h"
#include "ui/app.h"
#include "ui/viewport.h"

#define LATER_MS  250

static Widget dlg, list, name, b_ren, b_sel, b_place;
static int *defs, ndefs;        /* the list's sets, in order */
static int pick = -1;           /* the set picked, or -1 */
static long state = -1;         /* the model's undo state listed */
static int busy;
static XtIntervalId later;

static ed_model *sort_m;        /* the model qsort's by_name reads */

static ed_model *M_of(ed_app *a)
{
    return &a->model;
}

static int by_name(const void *pa, const void *pb)
{
    return strcmp(ed_md_def_name(sort_m, *(const int *)pa),
                  ed_md_def_name(sort_m, *(const int *)pb));
}

static void sens(void)
{
    XtSetSensitive(b_ren, pick > 0);
    XtSetSensitive(b_sel, pick > 0);
    XtSetSensitive(b_place, pick > 0);
    XtSetSensitive(name, pick > 0);
}

/* list again: the used components, by name */
static void update(ed_app *a, int force)
{
    ed_model *m = M_of(a);
    char line[ED_DEF_NAME + 40];
    XmString xs;
    int k, n, at = 0;

    if (dlg == NULL || !XtIsManaged(dlg) || m->un.open)
        return;
    if (!force && ed_un_state(&m->un) == state)
        return;
    state = ed_un_state(&m->un);
    ed_free(defs);
    defs = (int *)ed_malloc(((size_t)m->nsets + 1) * sizeof(int));
    ndefs = 0;
    for (k = 1; k < m->nsets; k++)
        if (ed_md_is_comp(m, k) && ed_md_uses(m, k) > 0)
            defs[ndefs++] = k;
    sort_m = m;
    qsort(defs, (size_t)ndefs, sizeof(int), by_name);
    XmListDeleteAllItems(list);
    for (k = 0; k < ndefs; k++) {
        n = ed_md_uses(m, defs[k]);
        ed_snprintf(line, sizeof line, "%s (%d)", ed_md_def_name(m, defs[k]),
                    n);
        xs = XmStringCreateLocalized(line);
        XmListAddItemUnselected(list, xs, 0);
        XmStringFree(xs);
        if (defs[k] == pick)
            at = k + 1;
    }
    if (at > 0) {
        XmListSelectPos(list, at, False);
    } else {
        pick = -1;
        XmTextFieldSetString(name, "");
    }
    sens();
}

static void later_cb(XtPointer client, XtIntervalId *id)
{
    ED_UNUSED(id);
    later = 0;
    update((ed_app *)client, 0);
}

static void model_cb(void *ctx, int what)
{
    ed_app *a = (ed_app *)ctx;

    ED_UNUSED(what);
    if (busy || dlg == NULL || !XtIsManaged(dlg) || later != 0)
        return;
    later = XtAppAddTimeOut(a->ctx, LATER_MS, later_cb, (XtPointer)a);
}

static void list_cb(Widget w, XtPointer client, XtPointer call)
{
    XmListCallbackStruct *cb = (XmListCallbackStruct *)call;
    ed_app *a = (ed_app *)client;

    ED_UNUSED(w);
    if (cb->item_position < 1 || cb->item_position > ndefs)
        return;
    pick = defs[cb->item_position - 1];
    XmTextFieldSetString(name, (char *)ed_md_def_name(M_of(a), pick));
    sens();
}

static void rename_def(ed_app *a)
{
    char *t;

    if (pick <= 0)
        return;
    t = XmTextFieldGetString(name);
    busy = 1;
    ed_vp_cancel(a->vp);
    if (ed_md_rename(M_of(a), pick, t) == ED_G_FAIL)
        ed_app_hint(a, a->res.hints[ED_HINT_REFUSED]);
    XtFree(t);
    ed_md_notify(M_of(a));
    ed_vp_changed(a->vp);
    busy = 0;
    update(a, 1);
}

/* its copies in the open context become the selection */
static void select_def(ed_app *a)
{
    ed_model *m = M_of(a);
    int i;

    if (pick <= 0)
        return;
    ed_vp_cancel(a->vp);
    ed_md_sel_clear(m);
    for (i = 1; i < ED_GN(m->as, ED_GI); i++)
        if (ed_g_alive(m->as, ED_GI, (ed_h)i) &&
            (int)ED_GIP(m->as, i)->def == pick)
            ed_md_sel_set(m, ED_SK_INST, (ed_h)i, ED_SEL_ADD);
    ed_md_changed(m, ED_MD_SEL);
    ed_md_notify(m);
    ed_vp_changed(a->vp);
}

static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;

    ED_UNUSED(call);
    if (w == b_ren || w == name)
        rename_def(a);
    else if (w == b_sel)
        select_def(a);
    else if (w == b_place && pick > 0)
        ed_vp_place(a->vp, pick);
    else
        XtUnmanageChild(dlg);
}

static Widget button(Widget parent, const char *nm, ed_app *a)
{
    Widget b = XmCreatePushButton(parent, (char *)nm, NULL, 0);

    XtAddCallback(b, XmNactivateCallback, button_cb, (XtPointer)a);
    XtManageChild(b);
    return b;
}

void ed_components(ed_app *a)
{
    Arg args[10];
    Widget row, lbl;
    int n;

    if (dlg == NULL) {
        n = 0;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        XtSetArg(args[n], XmNnoResize, False); n++;
        XtSetArg(args[n], XmNresizePolicy, XmRESIZE_GROW); n++;
        dlg = XmCreateFormDialog(a->top, "components", args, n);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNalignment, XmALIGNMENT_BEGINNING); n++;
        lbl = XmCreateLabel(dlg, "compText", args, n);
        XtManageChild(lbl);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        row = XmCreateRowColumn(dlg, "compButtons", args, n);
        b_ren = button(row, "rename", a);
        b_sel = button(row, "selectAll", a);
        b_place = button(row, "place", a);
        button(row, "close", a);
        XtManageChild(row);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, row); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNmaxLength, ED_DEF_NAME - 1); n++;
        name = XmCreateTextField(dlg, "compName", args, n);
        XtAddCallback(name, XmNactivateCallback, button_cb, (XtPointer)a);
        XtManageChild(name);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNtopWidget, lbl); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, name); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
        list = XmCreateScrolledList(dlg, "compList", args, n);
        XtAddCallback(list, XmNbrowseSelectionCallback, list_cb,
                      (XtPointer)a);
        XtManageChild(list);
        ed_md_watch(&a->model, model_cb, a);
    }
    if (XtIsManaged(dlg)) {
        XtUnmanageChild(dlg);
    } else {
        pick = -1;
        ed_app_panel_size(a, dlg, 0);
        XtManageChild(dlg);
        update(a, 1);
    }
}

int ed_components_shown(ed_app *a)
{
    ED_UNUSED(a);
    return dlg != NULL && XtIsManaged(dlg);
}
