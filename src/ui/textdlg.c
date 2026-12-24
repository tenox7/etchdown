/*
 * textdlg.c - Tools > 3D Text (UX_SPEC 8): a line of text, how high
 * its capital letters are, and how thick it is (0: flat).  Place hangs
 * it on the pointer as a paste: a group, put down with a click.
 */
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/TextF.h>
#include "port/ed_port.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "vcb/vcb.h"

#define TEXT_MAX 200            /* characters */

static Widget dlg, w_text, w_size, w_depth, b_place;

/* a field's length, mm; 0: it is not one */
static int length(ed_app *a, Widget w, double *mm)
{
    char *s = XmTextFieldGetString(w);
    ed_vcb v;
    int ok;

    ok = ed_vcb_parse(s, a->model.units, &v) && v.kind == ED_VCB_LIST &&
         v.n == 1 && v.v[0].kind == ED_VV_LEN;
    if (ok)
        *mm = v.v[0].v;
    XtFree(s);
    return ok;
}

static void place(ed_app *a)
{
    double size, depth;
    char *s;
    int rc;

    if (!length(a, w_size, &size) || !length(a, w_depth, &depth) ||
        !(size > 0.0) || depth < 0.0) {
        ed_app_hint(a, a->res.hints[ED_HINT_BADVALUE]);
        return;
    }
    s = XmTextFieldGetString(w_text);
    rc = ed_vp_place_text(a->vp, s, size, depth);
    XtFree(s);
    if (rc != ED_G_OK) {
        ed_app_hint(a, a->res.hints[ED_HINT_REFUSED]);
        return;
    }
    XtUnmanageChild(dlg);
}

static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(call);
    if (w == b_place || w == w_text || w == w_size || w == w_depth)
        place((ed_app *)client);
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

/* a row of the grid: a label, then a text field */
static Widget field(Widget grid, const char *label, const char *nm,
                    int max, ed_app *a)
{
    Arg args[2];
    Widget w;
    int n = 0;

    w = XmCreateLabel(grid, (char *)label, NULL, 0);
    XtManageChild(w);
    XtSetArg(args[n], XmNmaxLength, max); n++;
    w = XmCreateTextField(grid, (char *)nm, args, n);
    XtAddCallback(w, XmNactivateCallback, button_cb, (XtPointer)a);
    XtManageChild(w);
    return w;
}

void ed_text3d(ed_app *a)
{
    Arg args[10];
    Widget row, grid;
    int n;

    if (dlg == NULL) {
        n = 0;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        dlg = XmCreateFormDialog(a->top, "text3d", args, n);
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        row = XmCreateRowColumn(dlg, "textButtons", args, n);
        b_place = button(row, "place", a);
        button(row, "close", a);
        XtManageChild(row);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, row); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        XtSetArg(args[n], XmNpacking, XmPACK_COLUMN); n++;
        XtSetArg(args[n], XmNnumColumns, 3); n++;
        grid = XmCreateRowColumn(dlg, "textFields", args, n);
        w_text = field(grid, "textLabel", "text", TEXT_MAX, a);
        w_size = field(grid, "sizeLabel", "size", 30, a);
        w_depth = field(grid, "depthLabel", "depth", 30, a);
        XtManageChild(grid);
    }
    if (XtIsManaged(dlg))
        XtUnmanageChild(dlg);
    else
        XtManageChild(dlg);
}
