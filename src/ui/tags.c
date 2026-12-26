/*
 * tags.c - Window > Tags (UX_SPEC 9.6, 11): the model's tags, "[x]" when
 * shown, with how many groups use each.  Pick one, then: Show/Hide (or
 * double-click), Tag (the selected groups get it; "Untagged" takes it
 * off), New and Rename (from the name field), Delete.  Each is one undo
 * step.  The list is made again a moment after the model changes.
 */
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

static Widget dlg, list, name, b_new, b_ren, b_vis, b_set, b_del;
static ed_h *tags;              /* the rows' tags; row 1: untagged (0) */
static int ntags;
static ed_h pick;               /* the tag picked; 0 untagged */
static int picked;              /* a row is picked */
static long state = -1;
static int busy;
static XtIntervalId later;

static void sens(void)
{
    XtSetSensitive(b_ren, picked && pick != 0);
    XtSetSensitive(b_vis, picked && pick != 0);
    XtSetSensitive(b_del, picked && pick != 0);
    XtSetSensitive(b_set, picked);
}

static void update(ed_app *a, int force)
{
    ed_model *m = &a->model;
    char line[ED_DEF_NAME + 40];
    XmString xs;
    int i, at = 0;

    if (dlg == NULL || !XtIsManaged(dlg) || m->un.open)
        return;
    if (!force && ed_un_state(&m->un) == state)
        return;
    state = ed_un_state(&m->un);
    ed_free(tags);
    tags = (ed_h *)ed_malloc(((size_t)ED_GN(&m->s, ED_GT) + 1) *
                             sizeof(ed_h));
    ntags = 0;
    tags[ntags++] = 0;
    for (i = 1; i < ED_GN(&m->s, ED_GT); i++)
        if (ed_g_alive(&m->s, ED_GT, (ed_h)i))
            tags[ntags++] = (ed_h)i;
    XmListDeleteAllItems(list);
    for (i = 0; i < ntags; i++) {
        if (tags[i] == 0)
            ed_snprintf(line, sizeof line, "    %s",
                        a->res.sw[ED_SW_UNTAGGED]);
        else
            ed_snprintf(line, sizeof line, "[%c] %s (%d)",
                        ed_md_tag_hidden(m, tags[i]) ? ' ' : 'x',
                        ed_md_tag_name(m, tags[i]),
                        ed_md_tag_uses(m, tags[i]));
        xs = XmStringCreateLocalized(line);
        XmListAddItemUnselected(list, xs, 0);
        XmStringFree(xs);
        if (picked && tags[i] == pick)
            at = i + 1;
    }
    if (at > 0) {
        XmListSelectPos(list, at, False);
    } else {
        picked = 0;
        pick = 0;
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

/* run one tag operation, then show the outcome */
static void done(ed_app *a, int rc)
{
    if (rc == ED_G_FAIL)
        ed_app_hint(a, a->model.err[0] != '\0' ? a->model.err :
                    a->res.hints[ED_HINT_REFUSED]);
    a->model.err[0] = '\0';
    ed_md_notify(&a->model);
    ed_vp_changed(a->vp);
    busy = 0;
    update(a, 1);
}

static void act(ed_app *a, Widget w)
{
    ed_model *m = &a->model;
    char *t = NULL;
    ed_h h;
    int rc = ED_G_SHORT;

    busy = 1;
    ed_vp_cancel(a->vp);
    if (w == b_new || w == b_ren)
        t = XmTextFieldGetString(name);
    if (w == b_new) {
        h = ed_md_tag_new(m, t != NULL && t[0] != '\0' ? t : NULL);
        if (h != 0) {
            pick = h;
            picked = 1;
            rc = ED_G_OK;
        } else {
            rc = ED_G_FAIL;
        }
    } else if (w == b_ren && picked) {
        rc = ed_md_tag_rename(m, pick, t);
    } else if (w == b_vis && picked) {
        rc = ed_md_tag_show(m, pick, ed_md_tag_hidden(m, pick));
    } else if (w == b_set && picked) {
        rc = ed_md_tag_assign(m, pick);
    } else if (w == b_del && picked) {
        rc = ed_md_tag_delete(m, pick);
    }
    if (t != NULL)
        XtFree(t);
    done(a, rc);
}

static void list_cb(Widget w, XtPointer client, XtPointer call)
{
    XmListCallbackStruct *cb = (XmListCallbackStruct *)call;
    ed_app *a = (ed_app *)client;

    ED_UNUSED(w);
    if (cb->item_position < 1 || cb->item_position > ntags)
        return;
    pick = tags[cb->item_position - 1];
    picked = 1;
    XmTextFieldSetString(name, pick != 0 ?
                         (char *)ed_md_tag_name(&a->model, pick) : "");
    sens();
    if (cb->reason == XmCR_DEFAULT_ACTION && pick != 0)
        act(a, b_vis);
}

static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;

    ED_UNUSED(call);
    if (w == name)
        act(a, picked && pick != 0 ? b_ren : b_new);
    else if (w == b_new || w == b_ren || w == b_vis || w == b_set ||
             w == b_del)
        act(a, w);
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

void ed_tags(ed_app *a)
{
    Arg args[10];
    Widget row, row2;
    int n;

    if (dlg == NULL) {
        n = 0;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        XtSetArg(args[n], XmNnoResize, False); n++;
        XtSetArg(args[n], XmNresizePolicy, XmRESIZE_GROW); n++;
        dlg = XmCreateFormDialog(a->top, "tags", args, n);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        row2 = XmCreateRowColumn(dlg, "tagButtons2", args, n);
        b_set = button(row2, "assign", a);
        b_del = button(row2, "delete", a);
        button(row2, "close", a);
        XtManageChild(row2);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, row2); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        row = XmCreateRowColumn(dlg, "tagButtons", args, n);
        b_vis = button(row, "showHide", a);
        b_new = button(row, "new", a);
        b_ren = button(row, "rename", a);
        XtManageChild(row);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, row); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNmaxLength, ED_DEF_NAME - 1); n++;
        name = XmCreateTextField(dlg, "tagName", args, n);
        XtAddCallback(name, XmNactivateCallback, button_cb, (XtPointer)a);
        XtManageChild(name);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, name); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
        list = XmCreateScrolledList(dlg, "tagList", args, n);
        XtAddCallback(list, XmNbrowseSelectionCallback, list_cb,
                      (XtPointer)a);
        XtAddCallback(list, XmNdefaultActionCallback, list_cb,
                      (XtPointer)a);
        XtManageChild(list);
        ed_md_watch(&a->model, model_cb, a);
    }
    if (XtIsManaged(dlg)) {
        XtUnmanageChild(dlg);
    } else {
        picked = 0;
        pick = 0;
        ed_app_panel_size(a, dlg, 0);
        XtManageChild(dlg);
        update(a, 1);
    }
}

int ed_tags_shown(ed_app *a)
{
    ED_UNUSED(a);
    return dlg != NULL && XtIsManaged(dlg);
}
