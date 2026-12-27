/*
 * printer.c - View > Printer: the profiles of EtchDown*printers as
 * radio items (UX_SPEC 9.7).  The one chosen is the model's (saved in
 * its file) and sizes the bed in the view, Drop to Bed and Center on
 * Bed.  A model without one (new, or an older file) gets the default:
 * EtchDown*printerBed, named after the first profile of that size.
 * Choosing is not an undo step; it marks the model changed.
 */
#include <stdio.h>
#include <string.h>
#include <Xm/Xm.h>
#include <Xm/RowColumn.h>
#include <Xm/ToggleB.h>
#include "port/ed_port.h"
#include "doc/printer.h"
#include "ui/app.h"
#include "ui/viewport.h"

static ed_printer pr[ED_PR_MAX];
static Widget items[ED_PR_MAX];
static int npr;
static ed_v3 defbed;
static char defname[ED_PR_NAME];

/* the toggles show the model's printer */
static void sync(ed_app *a)
{
    int i, k = ed_pr_find(pr, npr, a->model.bedname, a->model.bed);

    for (i = 0; i < npr; i++)
        if (items[i] != NULL)
            XmToggleButtonSetState(items[i], i == k, False);
}

static void use(ed_app *a, ed_v3 bed, const char *name)
{
    a->bed = bed;
    a->model.bed = bed;
    ed_strlcpy(a->model.bedname, name, sizeof a->model.bedname);
    if (a->vp != NULL)
        ed_vp_bedsize(a->vp);
    sync(a);
    ed_menus_refresh(a);
}

static void chosen(Widget w, XtPointer client, XtPointer call)
{
    XmToggleButtonCallbackStruct *cb = (XmToggleButtonCallbackStruct *)call;
    ed_app *a = NULL;
    int i = (int)(long)client;
    XtPointer ud = NULL;
    Arg args[1];

    XtSetArg(args[0], XmNuserData, &ud);
    XtGetValues(w, args, 1);
    a = (ed_app *)ud;
    if (a == NULL || !cb->set || i < 0 || i >= npr)
        return;
    if (ed_pr_find(pr, npr, a->model.bedname, a->model.bed) == i)
        return;
    use(a, pr[i].bed, pr[i].name);
    a->saved = -1;                      /* no undo state: changed */
    ed_file_title(a);
}

static void fmt(double v, char *t, size_t n)
{
    ed_snprintf(t, n, "%g", v);
}

void ed_printer_menu(ed_app *a, Widget menu)
{
    char name[32], x[32], y[32], z[32], label[200];
    XmString s;
    Arg args[5];
    int i, n, bad;

    npr = ed_pr_parse(a->res.printers, pr, ED_PR_MAX, &bad);
    if (bad > 0)
        ed_warn("EtchDown*printers: %d entr%s not \"Name: W x D x H\"",
                bad, bad == 1 ? "y is" : "ies are");
    defbed = a->bed;
    defname[0] = '\0';
    for (i = 0; i < npr; i++)
        if (pr[i].bed.x == defbed.x && pr[i].bed.y == defbed.y &&
            pr[i].bed.z == defbed.z) {
            ed_strlcpy(defname, pr[i].name, sizeof defname);
            break;
        }
    XtSetArg(args[0], XmNradioBehavior, True);
    XtSetValues(menu, args, 1);
    for (i = 0; i < npr; i++) {
        fmt(pr[i].bed.x, x, sizeof x);
        fmt(pr[i].bed.y, y, sizeof y);
        fmt(pr[i].bed.z, z, sizeof z);
        ed_snprintf(label, sizeof label, a->res.printer_item, pr[i].name,
                    x, y, z);
        ed_snprintf(name, sizeof name, "printer%d", i);
        n = 0;
        XtSetArg(args[n], XmNindicatorType, XmONE_OF_MANY); n++;
        XtSetArg(args[n], XmNvisibleWhenOff, True); n++;
        XtSetArg(args[n], XmNuserData, (XtPointer)a); n++;
        items[i] = XmCreateToggleButton(menu, name, args, n);
        /* the button has the font (the menu has none) */
        s = ed_ui_xmstr(items[i], label);
        XtSetArg(args[0], XmNlabelString, s);
        XtSetValues(items[i], args, 1);
        XmStringFree(s);
        XtAddCallback(items[i], XmNvalueChangedCallback, chosen,
                      (XtPointer)(long)i);
        XtManageChild(items[i]);
    }
}

void ed_printer_model(ed_app *a)
{
    if (a->model.bed.x > 0.0 && a->model.bed.y > 0.0 &&
        a->model.bed.z > 0.0)
        use(a, a->model.bed, a->model.bedname);
    else
        use(a, defbed, defname);
}
