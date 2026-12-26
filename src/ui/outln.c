/*
 * outln.c - Window > Outliner (UX_SPEC 11): every group and component
 * in the model as a tree (doc/outline.h).  A click opens the group it
 * lies in and selects it; a double-click opens it.  The row of the
 * selection or the open group is highlighted.  The list is made again
 * a moment after the model changes.
 */
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include "port/ed_port.h"
#include "doc/outline.h"
#include "ui/app.h"
#include "ui/viewport.h"

#define LATER_MS  250

static Widget dlg, list;
static ed_orow *rows;
static int nrows;
static int busy;
static XtIntervalId later;

/* the rows again, and the current one shown */
static void update(ed_app *a)
{
    ed_model *m = &a->model;
    XmString *xs;
    ed_sbuf b;
    int i, cur;

    if (dlg == NULL || !XtIsManaged(dlg) || m->un.open)
        return;
    ed_free(rows);
    nrows = ed_ol_build(m, &rows);
    xs = (XmString *)ed_malloc((size_t)nrows * sizeof(XmString));
    ed_sb_init(&b);
    for (i = 0; i < nrows; i++) {
        ed_ol_text(m, &rows[i], a->res.path_model, a->res.path_group, &b);
        xs[i] = XmStringCreateLocalized(b.s);
    }
    ed_sb_free(&b);
    XmListDeleteAllItems(list);
#if XmVersion < 1002            /* Motif 1.1 (IRIX 4) */
    for (i = 0; i < nrows; i++)
        XmListAddItemUnselected(list, xs[i], 0);
#else
    XmListAddItemsUnselected(list, xs, nrows, 0);
#endif
    for (i = 0; i < nrows; i++)
        XmStringFree(xs[i]);
    ed_free(xs);
    cur = ed_ol_current(m, rows, nrows);
    if (cur >= 0) {
        XmListSelectPos(list, cur + 1, False);
#if XmVersion >= 1002           /* Motif 1.1 has no keyboard position */
        XmListSetKbdItemPos(list, cur + 1);
#endif
    }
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

static void pick(ed_app *a, int pos, int open)
{
    if (pos < 1 || pos > nrows)
        return;
    busy = 1;
    ed_vp_cancel(a->vp);
    ed_ol_pick(&a->model, &rows[pos - 1], open);
    ed_md_notify(&a->model);
    ed_vp_changed(a->vp);
    busy = 0;
    update(a);
}

static void browse_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    pick((ed_app *)client, ((XmListCallbackStruct *)call)->item_position,
         0);
}

static void default_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    pick((ed_app *)client, ((XmListCallbackStruct *)call)->item_position,
         1);
}

static void close_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(client);
    ED_UNUSED(call);
    XtUnmanageChild(dlg);
}

void ed_outliner(ed_app *a)
{
    Arg args[10];
    Widget b;
    int n;

    if (dlg == NULL) {
        n = 0;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        XtSetArg(args[n], XmNnoResize, False); n++;
        XtSetArg(args[n], XmNresizePolicy, XmRESIZE_GROW); n++;
        dlg = XmCreateFormDialog(a->top, "outliner", args, n);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        b = XmCreatePushButton(dlg, "close", args, n);
        XtAddCallback(b, XmNactivateCallback, close_cb, (XtPointer)a);
        XtManageChild(b);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, b); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
        list = XmCreateScrolledList(dlg, "outlineList", args, n);
        XtAddCallback(list, XmNbrowseSelectionCallback, browse_cb,
                      (XtPointer)a);
        XtAddCallback(list, XmNdefaultActionCallback, default_cb,
                      (XtPointer)a);
        XtManageChild(list);
        ed_md_watch(&a->model, model_cb, a);
    }
    if (XtIsManaged(dlg)) {
        XtUnmanageChild(dlg);
    } else {
        ed_app_panel_size(a, dlg, 0);
        XtManageChild(dlg);
        update(a);
    }
}

int ed_outliner_shown(ed_app *a)
{
    ED_UNUSED(a);
    return dlg != NULL && XtIsManaged(dlg);
}
