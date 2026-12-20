/*
 * pages.c - a settings dialog in pages (pages.h), the C of ttr's
 * tx::PagedDialog.  Motif 1.1 has no frame titles: there the title is
 * the frame's first row.
 */
#include <stdio.h>
#include <string.h>
#include <Xm/Xm.h>
#include <X11/StringDefs.h>     /* XtRString: X11R4's Xm.h has none */
#include <Xm/Form.h>
#include <Xm/Frame.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Separator.h>
#include "port/ed_port.h"
#include "ui/xmcompat.h"
#include "ui/pages.h"

#define ROW_GAP 4               /* between a row's widgets */
#define NO_SIZE 32767           /* a size over this is not set yet */

typedef struct { String title; } page_res;

static XtResource title_res[] = {
    { "title", "Title", XtRString, sizeof(String),
      XtOffsetOf(page_res, title), XtRString, NULL }
};

static void list_cb(Widget w, XtPointer client, XtPointer call)
{
    XmListCallbackStruct *cbs = (XmListCallbackStruct *)call;

    ED_UNUSED(w);
    ed_pg_show((ed_pages *)client, cbs->item_position - 1);
}

Widget ed_pg_create(ed_pages *p, Widget parent, const char *name,
                    const char *const *pages, int n)
{
    XmString items[ED_PG_MAX];
    page_res r;
    Arg args[8];
    int i, k;

    if (n > ED_PG_MAX)
        n = ED_PG_MAX;
    memset(p, 0, sizeof *p);
    p->n = n;
    k = 0;
    XtSetArg(args[k], XmNautoUnmanage, False); k++;
    XtSetArg(args[k], XmNmarginWidth, 10); k++;
    XtSetArg(args[k], XmNmarginHeight, 10); k++;
    p->dlg = XmCreateFormDialog(parent, (char *)name, args, k);

    /* the pages' names, from <dialog>.<page>.title */
    for (i = 0; i < n; i++) {
        r.title = NULL;
        XtGetSubresources(p->dlg, (XtPointer)&r, (char *)pages[i], "Page",
                          title_res, XtNumber(title_res), NULL, 0);
        items[i] = XmStringCreateLocalized(r.title != NULL ? r.title
                                           : (char *)pages[i]);
    }
    k = 0;
    XtSetArg(args[k], XmNitems, items); k++;
    XtSetArg(args[k], XmNitemCount, n); k++;
    XtSetArg(args[k], XmNvisibleItemCount, n > 4 ? n : 4); k++;
    XtSetArg(args[k], XmNselectionPolicy, XmBROWSE_SELECT); k++;
    XtSetArg(args[k], XmNlistMarginWidth, 4); k++;
    p->list = XmCreateScrolledList(p->dlg, "categories", args, k);
    for (i = 0; i < n; i++)
        XmStringFree(items[i]);
    XtAddCallback(p->list, XmNbrowseSelectionCallback, list_cb,
                  (XtPointer)p);
    k = 0;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
    XtSetValues(XtParent(p->list), args, k);
    XtManageChild(p->list);

    /* the pages, on top of each other; one is managed */
    k = 0;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_WIDGET); k++;
    XtSetArg(args[k], XmNleftWidget, XtParent(p->list)); k++;
    XtSetArg(args[k], XmNleftOffset, 10); k++;
    XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
    p->content = XmCreateForm(p->dlg, "pages", args, k);
    for (i = 0; i < n; i++) {
        k = 0;
        XtSetArg(args[k], XmNorientation, XmVERTICAL); k++;
        XtSetArg(args[k], XmNspacing, 6); k++;
        XtSetArg(args[k], XmNmarginWidth, 0); k++;
        XtSetArg(args[k], XmNmarginHeight, 0); k++;
        XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
        XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
        XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
        p->page[i] = XmCreateRowColumn(p->content, (char *)pages[i],
                                       args, k);
    }
    return p->dlg;
}

Widget ed_pg_frame(ed_pages *p, Widget page, const char *name)
{
    Widget f, rc, t;
    Arg args[3];
    int k;

    ED_UNUSED(p);
    f = XmCreateFrame(page, "frame", NULL, 0);
    k = 0;
    XtSetArg(args[k], XmNorientation, XmVERTICAL); k++;
    XtSetArg(args[k], XmNmarginWidth, 8); k++;
    XtSetArg(args[k], XmNmarginHeight, 6); k++;
    rc = XmCreateRowColumn(f, "rows", args, k);
#if XmVersion >= 1002
    XtSetArg(args[0], XmNchildType, XmFRAME_TITLE_CHILD);
    t = XmCreateLabel(f, (char *)name, args, 1);
#else
    t = XmCreateLabel(rc, (char *)name, NULL, 0);
#endif
    XtManageChild(t);
    XtManageChild(rc);
    XtManageChild(f);
    return rc;
}

Widget ed_pg_row(ed_pages *p, Widget rows, const char *label)
{
    Widget rc, l;
    Arg args[4];
    int k;

    rc = XmCreateForm(rows, "row", NULL, 0);
    k = 0;
    XtSetArg(args[k], XmNalignment, XmALIGNMENT_BEGINNING); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNbottomAttachment, XmATTACH_FORM); k++;
    l = XmCreateLabel(rc, (char *)label, args, k);
    XtManageChild(l);
    if (p->nlab < ED_PG_ROWS)
        p->lab[p->nlab++] = l;
    return rc;                          /* managed by ed_pg_finish */
}

/* a row's widgets one after the other, from its label; a Form, not a
 * RowColumn, so a widget that grows is cut at the edge, not wrapped
 * onto a line of its own out of sight. */
static void chain(Widget row)
{
    WidgetList ch = NULL;
    Cardinal n = 0, i;
    XtWidgetGeometry g;
    Dimension w, h;
#if XmVersion < 1002
    Dimension rw = 0, rh = 0;
#endif
    Arg args[6];
    int k;

    XtVaGetValues(row, XmNchildren, &ch, XmNnumChildren, &n, NULL);
    for (i = 0; i < n; i++) {
        k = 0;
        /* a Scale or a RowColumn made in an unmanaged Form is not yet
         * its size (0x0, 16x16; Motif 1.1: 65535), and the Form would
         * take that as it */
        w = h = 0;
        XtVaGetValues(ch[i], XmNwidth, &w, XmNheight, &h, NULL);
        if (i > 0) {                    /* 0: the label (ed_pg_row) */
            XtQueryGeometry(ch[i], NULL, &g);
            if (w < g.width || h < g.height || w > NO_SIZE ||
                h > NO_SIZE) {
                w = g.width;
                h = g.height;
                XtSetArg(args[k], XmNwidth, w); k++;
                XtSetArg(args[k], XmNheight, h); k++;
            }
            XtSetArg(args[k], XmNleftAttachment, XmATTACH_WIDGET); k++;
            XtSetArg(args[k], XmNleftWidget, ch[i - 1]); k++;
            XtSetArg(args[k], XmNleftOffset, ROW_GAP); k++;
            XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
            XtSetValues(ch[i], args, k);
        }
#if XmVersion < 1002
        rw += w + (i > 0 ? ROW_GAP : 0);
        if (h > rh)
            rh = h;
#endif
    }
#if XmVersion < 1002
    /* Motif 1.1: a Form that is not on the screen yet says it is 1 x 1,
     * and ed_pg_finish would make the pages too small */
    k = 0;
    XtSetArg(args[k], XmNwidth, rw); k++;
    XtSetArg(args[k], XmNheight, rh); k++;
    XtSetValues(row, args, k);
#endif
    XtManageChild(row);
}

static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_pages *p;
    int which;

    ED_UNUSED(call);
    p = NULL;
    XtVaGetValues(w, XmNuserData, &p, NULL);
    which = (int)(long)client;
    if (p != NULL && p->pressed != NULL)
        p->pressed(which, p->data);
}

void ed_pg_finish(ed_pages *p, ed_pg_pressed pressed, void *data)
{
    static const char *const names[3] = { "cancel", "apply", "ok" };
    static const int which[3] = { ED_PG_CANCEL, ED_PG_APPLY, ED_PG_OK };
    XtWidgetGeometry g;
    Dimension lw = 0, pw = 0, ph = 0;
    Widget sep, b, right = NULL;
    Arg args[10];
    int i, k;

    p->pressed = pressed;
    p->data = data;

    /* every row's label as wide as the widest */
    for (i = 0; i < p->nlab; i++) {
        XtQueryGeometry(p->lab[i], NULL, &g);
        if (g.width > lw)
            lw = g.width;
    }
    for (i = 0; i < p->nlab; i++) {
        k = 0;
        XtSetArg(args[k], XmNrecomputeSize, False); k++;
        XtSetArg(args[k], XmNwidth, lw); k++;
        XtSetValues(p->lab[i], args, k);
        chain(XtParent(p->lab[i]));
    }

    /* the page area as big as the biggest page, so a page change does
     * not resize the dialog */
    for (i = 0; i < p->n; i++) {
        XtQueryGeometry(p->page[i], NULL, &g);
        if (g.width > pw)
            pw = g.width;
        if (g.height > ph)
            ph = g.height;
    }
    k = 0;
    XtSetArg(args[k], XmNwidth, pw); k++;
    XtSetArg(args[k], XmNheight, ph); k++;
    XtSetArg(args[k], XmNresizePolicy, XmRESIZE_GROW); k++;
    XtSetValues(p->content, args, k);
    ed_pg_show(p, p->shown);
    XtManageChild(p->content);

    k = 0;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_WIDGET); k++;
    XtSetArg(args[k], XmNtopWidget, p->content); k++;
    XtSetArg(args[k], XmNtopOffset, 10); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
    sep = XmCreateSeparator(p->dlg, "sep", args, k);
    XtManageChild(sep);

    /* right to left: Cancel, Apply, OK */
    for (i = 0; i < 3; i++) {
        k = 0;
        XtSetArg(args[k], XmNuserData, (XtPointer)p); k++;
        XtSetArg(args[k], XmNtopAttachment, XmATTACH_WIDGET); k++;
        XtSetArg(args[k], XmNtopWidget, sep); k++;
        XtSetArg(args[k], XmNtopOffset, 6); k++;
        XtSetArg(args[k], XmNbottomAttachment, XmATTACH_FORM); k++;
        if (right != NULL) {
            XtSetArg(args[k], XmNrightAttachment, XmATTACH_WIDGET); k++;
            XtSetArg(args[k], XmNrightWidget, right); k++;
            XtSetArg(args[k], XmNrightOffset, 6); k++;
        } else {
            XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
        }
        b = XmCreatePushButton(p->dlg, (char *)names[i], args, k);
        XtAddCallback(b, XmNactivateCallback, button_cb,
                      (XtPointer)(long)which[i]);
        XtManageChild(b);
        right = b;
        k = 0;
        if (which[i] == ED_PG_OK) {
            XtSetArg(args[k], XmNdefaultButton, b); k++;
        } else if (which[i] == ED_PG_CANCEL) {
            XtSetArg(args[k], XmNcancelButton, b); k++;
        }
        if (k > 0)
            XtSetValues(p->dlg, args, k);
    }
}

void ed_pg_show(ed_pages *p, int i)
{
    int j;

    if (i < 0 || i >= p->n)
        i = 0;
    p->shown = i;
    for (j = 0; j < p->n; j++)
        if (j != i)
            XtUnmanageChild(p->page[j]);
    XtManageChild(p->page[i]);
    XmListSelectPos(p->list, i + 1, False);
}
