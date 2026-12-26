/*
 * matwin.c - Window > Materials (UX_SPEC 9.8, 11): the current material
 * (the Paint Bucket's) in a swatch, a library of colors (from the
 * materialLibrary resource), and the model's materials with how many
 * faces and groups use each.  Click a swatch or a row: it becomes the
 * current material and the Paint Bucket starts.  New makes a material
 * from the name and the Red, Green and Blue sliders; Apply changes the
 * picked one; Delete removes it (what had it gets the default).  Each is
 * one undo step.  The list is made again a moment after the model
 * changes.
 */
#include <stdlib.h>
#include <string.h>
#include <Xm/Xm.h>
#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Scale.h>
#include <Xm/TextF.h>
#include "port/ed_port.h"
#include "doc/material.h"
#include "ui/app.h"
#include "ui/viewport.h"

#define LATER_MS  250
#define NLIB_MAX  48            /* library colors */
#define SW        20            /* a swatch, pixels */
#define GAP       3
#define PER_ROW   8
#define NOPIX     (~0UL)        /* a library color without its cell yet */

typedef struct {
    char          name[ED_DEF_NAME];
    unsigned long rgb, pix;
} swatch;

static Widget dlg, cur_da, cur_lbl, lib_da, list, name, sc[3];
static Widget b_new, b_set, b_del;
static swatch lib[NLIB_MAX];
static int nlib;
static ed_h *rows;              /* the rows' materials; row 1: default */
static int nrows;
static ed_h pick;               /* the material picked; 0 the default */
static int picked;
static long state = -1;
static int busy;
static XtIntervalId later;
static GC gc;
static unsigned long cur_pix;   /* the swatch's cell, while ours */
static int have_pix;
static ed_app *A;

/* ---- colors ---------------------------------------------------------- */

static Colormap cmap_of(Widget w)
{
    Colormap cm = 0;
    Arg args[1];

    XtSetArg(args[0], XmNcolormap, &cm);
    XtGetValues(w, args, 1);
    return cm;
}

/* a cell for rgb in w's colormap: *own 1 if it is allocated (free it),
   0 the nearest of a full colormap */
static unsigned long pixel(Widget w, unsigned long rgb, int *own)
{
    Display *dpy = XtDisplay(w);
    Colormap cm = cmap_of(w);
    XColor c, q[256];
    long d, best = -1, dr, dg, db;
    int i, n;
    unsigned long pix = 0;

    c.red = (unsigned short)(((rgb >> 16) & 0xFF) * 257);
    c.green = (unsigned short)(((rgb >> 8) & 0xFF) * 257);
    c.blue = (unsigned short)((rgb & 0xFF) * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    if (XAllocColor(dpy, cm, &c)) {
        *own = 1;
        return c.pixel;
    }
    *own = 0;
    n = DefaultVisual(dpy, DefaultScreen(dpy))->map_entries;
    if (n > 256)
        n = 256;
    for (i = 0; i < n; i++)
        q[i].pixel = (unsigned long)i;
    XQueryColors(dpy, cm, q, n);
    for (i = 0; i < n; i++) {
        dr = ((long)q[i].red - c.red) >> 8;
        dg = ((long)q[i].green - c.green) >> 8;
        db = ((long)q[i].blue - c.blue) >> 8;
        d = dr * dr + dg * dg + db * db;
        if (best < 0 || d < best) {
            best = d;
            pix = q[i].pixel;
        }
    }
    return pix;
}

/* the library from the resource: "Name RRGGBB, Name RRGGBB, ..." */
static void read_lib(const char *res)
{
    char item[ED_DEF_NAME + 16], *sp;
    const char *p = res, *e;
    size_t k;

    nlib = 0;
    while (p != NULL && *p != '\0' && nlib < NLIB_MAX) {
        while (*p == ' ' || *p == ',' || *p == '\t' || *p == '\n')
            p++;
        if (*p == '\0')
            break;
        e = strchr(p, ',');
        k = e != NULL ? (size_t)(e - p) : strlen(p);
        if (k >= sizeof item)
            k = sizeof item - 1;
        memcpy(item, p, k);
        item[k] = '\0';
        while (k > 0 && (item[k - 1] == ' ' || item[k - 1] == '\t'))
            item[--k] = '\0';
        sp = strrchr(item, ' ');
        if (sp != NULL) {
            *sp = '\0';
            ed_strlcpy(lib[nlib].name, item, sizeof lib[nlib].name);
            lib[nlib].rgb = strtoul(sp + 1, NULL, 16) & 0xFFFFFFUL;
            lib[nlib].pix = NOPIX;
            nlib++;
        }
        p = e;
    }
}

/* ---- drawing --------------------------------------------------------- */

static unsigned long scales_rgb(void)
{
    int v[3], i;

    for (i = 0; i < 3; i++)
        XmScaleGetValue(sc[i], &v[i]);
    return ((unsigned long)v[0] << 16) | ((unsigned long)v[1] << 8) |
           (unsigned long)v[2];
}

/* the GC both swatches draw with, made on first use */
static void need_gc(Widget w)
{
    if (gc == NULL)
        gc = XCreateGC(XtDisplay(w), XtWindow(w), 0, NULL);
}

static void draw_cur(void)
{
    Display *dpy;
    Dimension w = 0, h = 0;
    Arg args[2];
    int own;

    if (cur_da == NULL || !XtIsRealized(cur_da))
        return;
    need_gc(cur_da);
    dpy = XtDisplay(cur_da);
    if (have_pix)
        XFreeColors(dpy, cmap_of(cur_da), &cur_pix, 1, 0UL);
    cur_pix = pixel(cur_da, scales_rgb(), &own);
    have_pix = own;
    XtSetArg(args[0], XmNwidth, &w);
    XtSetArg(args[1], XmNheight, &h);
    XtGetValues(cur_da, args, 2);
    if (w < 3 || h < 3)
        return;
    XSetForeground(dpy, gc, cur_pix);
    XFillRectangle(dpy, XtWindow(cur_da), gc, 1, 1, (unsigned)w - 2,
                   (unsigned)h - 2);
    XSetForeground(dpy, gc, BlackPixelOfScreen(XtScreen(cur_da)));
    XDrawRectangle(dpy, XtWindow(cur_da), gc, 0, 0, (unsigned)w - 1,
                   (unsigned)h - 1);
}

static void draw_lib(void)
{
    Display *dpy;
    int i, x, y, own;

    if (lib_da == NULL || !XtIsRealized(lib_da))
        return;
    need_gc(lib_da);
    dpy = XtDisplay(lib_da);
    for (i = 0; i < nlib; i++) {
        if (lib[i].pix == NOPIX)
            lib[i].pix = pixel(lib_da, lib[i].rgb, &own);
        x = GAP + (i % PER_ROW) * (SW + GAP);
        y = GAP + (i / PER_ROW) * (SW + GAP);
        XSetForeground(dpy, gc, lib[i].pix);
        XFillRectangle(dpy, XtWindow(lib_da), gc, x, y, SW, SW);
        XSetForeground(dpy, gc, BlackPixelOfScreen(XtScreen(lib_da)));
        XDrawRectangle(dpy, XtWindow(lib_da), gc, x, y, SW, SW);
    }
}

static void expose_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(client);
    ED_UNUSED(call);
    if (w == cur_da)
        draw_cur();
    else
        draw_lib();
}

/* ---- the current material -------------------------------------------- */

static void set_scales(unsigned long rgb)
{
    XmScaleSetValue(sc[0], (int)((rgb >> 16) & 0xFF));
    XmScaleSetValue(sc[1], (int)((rgb >> 8) & 0xFF));
    XmScaleSetValue(sc[2], (int)(rgb & 0xFF));
}

/* show the Paint Bucket's material */
static void show_cur(void)
{
    unsigned long rgb;
    const char *n;
    XmString xs;
    Arg args[1];

    if (dlg == NULL)
        return;
    n = ed_bucket_get(&rgb);
    xs = XmStringCreateLocalized(n != NULL ? (char *)n :
                                 A->res.iw[ED_IW_DEFMAT]);
    XtSetArg(args[0], XmNlabelString, xs);
    XtSetValues(cur_lbl, args, 1);
    XmStringFree(xs);
    XmTextFieldSetString(name, n != NULL ? (char *)n : "");
    set_scales(rgb);
    draw_cur();
}

static void changed(void)
{
    if (!busy)
        show_cur();
}

/* name and rgb become the current material; the Paint Bucket starts */
static void take(const char *n, unsigned long rgb)
{
    busy = 1;
    ed_bucket_set(n, rgb);
    busy = 0;
    show_cur();
    if (A->tool != &ed_tool_bucket)
        ed_vp_tool(A->vp, &ed_tool_bucket);
}

/* ---- the model's materials ------------------------------------------- */

static void sens(void)
{
    XtSetSensitive(b_set, picked && pick != 0);
    XtSetSensitive(b_del, picked && pick != 0);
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
    ed_free(rows);
    rows = (ed_h *)ed_malloc(((size_t)ED_GN(&m->s, ED_GM) + 1) *
                             sizeof(ed_h));
    nrows = 0;
    rows[nrows++] = 0;
    for (i = 1; i < ED_GN(&m->s, ED_GM); i++)
        if (ed_g_alive(&m->s, ED_GM, (ed_h)i))
            rows[nrows++] = (ed_h)i;
    XmListDeleteAllItems(list);
    for (i = 0; i < nrows; i++) {
        if (rows[i] == 0)
            ed_snprintf(line, sizeof line, "%s", a->res.iw[ED_IW_DEFMAT]);
        else
            ed_snprintf(line, sizeof line, "%s (%d)  #%06lX",
                        ed_md_mat_name(m, rows[i]),
                        ed_md_mat_uses(m, rows[i]),
                        ed_md_mat_rgb(m, rows[i], 0));
        xs = XmStringCreateLocalized(line);
        XmListAddItemUnselected(list, xs, 0);
        XmStringFree(xs);
        if (picked && rows[i] == pick)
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
    char *t;
    const char *cn;
    ed_h h;
    int rc = ED_G_SHORT;

    busy = 1;
    ed_vp_cancel(a->vp);
    t = XmTextFieldGetString(name);
    if (w == b_new) {
        h = ed_md_mat_new(m, t != NULL && t[0] != '\0' ? t : NULL,
                          scales_rgb());
        rc = h != 0 ? ED_G_OK : ED_G_FAIL;
        if (h != 0) {
            pick = h;
            picked = 1;
            done(a, rc);
            take(ed_md_mat_name(m, h), ed_md_mat_rgb(m, h, 0));
            XtFree(t);
            return;
        }
    } else if (w == b_set && picked && pick != 0) {
        cn = ed_bucket_get(NULL);
        h = cn != NULL ? ed_md_mat_find(m, cn) : 0;
        rc = ed_md_mat_edit(m, pick, t, scales_rgb());
        if (rc != ED_G_FAIL && h == pick)
            ed_bucket_set(ed_md_mat_name(m, pick),
                          ed_md_mat_rgb(m, pick, 0));
    } else if (w == b_del && picked && pick != 0) {
        cn = ed_bucket_get(NULL);
        h = cn != NULL ? ed_md_mat_find(m, cn) : 0;
        rc = ed_md_mat_delete(m, pick);
        if (rc != ED_G_FAIL && h == pick)
            ed_bucket_set(NULL, 0);
        picked = 0;
        pick = 0;
    }
    if (t != NULL)
        XtFree(t);
    done(a, rc);
    show_cur();
}

/* ---- callbacks ------------------------------------------------------- */

static void list_cb(Widget w, XtPointer client, XtPointer call)
{
    XmListCallbackStruct *cb = (XmListCallbackStruct *)call;
    ed_app *a = (ed_app *)client;

    ED_UNUSED(w);
    if (cb->item_position < 1 || cb->item_position > nrows)
        return;
    pick = rows[cb->item_position - 1];
    picked = 1;
    sens();
    if (pick == 0)
        take(NULL, 0);
    else
        take(ed_md_mat_name(&a->model, pick),
             ed_md_mat_rgb(&a->model, pick, 0));
}

static void lib_cb(Widget w, XtPointer client, XtPointer call)
{
    XmDrawingAreaCallbackStruct *cb = (XmDrawingAreaCallbackStruct *)call;
    int x, y, i;

    ED_UNUSED(w);
    ED_UNUSED(client);
    if (cb->event == NULL || cb->event->type != ButtonPress)
        return;
    x = (cb->event->xbutton.x - GAP) / (SW + GAP);
    y = (cb->event->xbutton.y - GAP) / (SW + GAP);
    i = y * PER_ROW + x;
    if (x < 0 || x >= PER_ROW || y < 0 || i >= nlib)
        return;
    XmListDeselectAllItems(list);
    picked = 0;
    pick = 0;
    sens();
    take(lib[i].name, lib[i].rgb);
}

static void scale_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(client);
    ED_UNUSED(call);
    draw_cur();
}

static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;

    ED_UNUSED(call);
    if (w == name)
        act(a, picked && pick != 0 ? b_set : b_new);
    else if (w == b_new || w == b_set || w == b_del)
        act(a, w);
    else
        XtUnmanageChild(dlg);
}

/* ---- making the window ----------------------------------------------- */

static Widget button(Widget parent, const char *nm, ed_app *a)
{
    Widget b = XmCreatePushButton(parent, (char *)nm, NULL, 0);

    XtAddCallback(b, XmNactivateCallback, button_cb, (XtPointer)a);
    XtManageChild(b);
    return b;
}

/* a child of the form under w (NULL: at the top), across the form */
static int below(Arg *args, Widget w)
{
    int n = 0;

    if (w == NULL) {
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    } else {
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNtopWidget, w); n++;
    }
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
    return n;
}

static void make(ed_app *a)
{
    static const char *const snames[3] = { "red", "green", "blue" };
    Arg args[12];
    Widget row, top, bot;
    int n, i;

    n = 0;
    XtSetArg(args[n], XmNautoUnmanage, False); n++;
    XtSetArg(args[n], XmNnoResize, False); n++;
    XtSetArg(args[n], XmNresizePolicy, XmRESIZE_GROW); n++;
    dlg = XmCreateFormDialog(a->top, "materials", args, n);

    /* the current swatch and its name */
    n = 0;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNwidth, 3 * SW); n++;
    XtSetArg(args[n], XmNheight, 2 * SW); n++;
    XtSetArg(args[n], XmNtopOffset, GAP); n++;
    XtSetArg(args[n], XmNleftOffset, GAP); n++;
    cur_da = XmCreateDrawingArea(dlg, "current", args, n);
    XtAddCallback(cur_da, XmNexposeCallback, expose_cb, NULL);
    XtManageChild(cur_da);
    n = 0;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_OPPOSITE_WIDGET); n++;
    XtSetArg(args[n], XmNtopWidget, cur_da); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_OPPOSITE_WIDGET); n++;
    XtSetArg(args[n], XmNbottomWidget, cur_da); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNleftWidget, cur_da); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNalignment, XmALIGNMENT_BEGINNING); n++;
    cur_lbl = XmCreateLabel(dlg, "currentName", args, n);
    XtManageChild(cur_lbl);

    /* the library */
    read_lib(a->res.mat_lib);
    n = below(args, cur_da);
    XtSetArg(args[n], XmNheight,
             GAP + ((nlib + PER_ROW - 1) / PER_ROW) * (SW + GAP)); n++;
    XtSetArg(args[n], XmNwidth, GAP + PER_ROW * (SW + GAP)); n++;
    XtSetArg(args[n], XmNtopOffset, GAP); n++;
    lib_da = XmCreateDrawingArea(dlg, "library", args, n);
    XtAddCallback(lib_da, XmNexposeCallback, expose_cb, NULL);
    XtAddCallback(lib_da, XmNinputCallback, lib_cb, NULL);
    XtManageChild(lib_da);

    /* from the bottom up: buttons, sliders, name; the list fills */
    n = 0;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
    row = XmCreateRowColumn(dlg, "matButtons", args, n);
    b_new = button(row, "new", a);
    b_set = button(row, "apply", a);
    b_del = button(row, "delete", a);
    button(row, "close", a);
    XtManageChild(row);
    bot = row;
    for (i = 2; i >= 0; i--) {
        n = 0;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, bot); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
        XtSetArg(args[n], XmNmaximum, 255); n++;
        XtSetArg(args[n], XmNshowValue, True); n++;
        sc[i] = XmCreateScale(dlg, (char *)snames[i], args, n);
        XtAddCallback(sc[i], XmNvalueChangedCallback, scale_cb, NULL);
        XtAddCallback(sc[i], XmNdragCallback, scale_cb, NULL);
        XtManageChild(sc[i]);
        bot = sc[i];
    }
    n = 0;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNbottomWidget, bot); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNmaxLength, ED_DEF_NAME - 1); n++;
    name = XmCreateTextField(dlg, "matName", args, n);
    XtAddCallback(name, XmNactivateCallback, button_cb, (XtPointer)a);
    XtManageChild(name);
    top = lib_da;
    n = below(args, top);
    XtSetArg(args[n], XmNtopOffset, GAP); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNbottomWidget, name); n++;
    XtSetArg(args[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
    list = XmCreateScrolledList(dlg, "matList", args, n);
    XtAddCallback(list, XmNbrowseSelectionCallback, list_cb, (XtPointer)a);
    XtAddCallback(list, XmNdefaultActionCallback, list_cb, (XtPointer)a);
    XtManageChild(list);
    ed_md_watch(&a->model, model_cb, a);
    ed_bucket_changed = changed;
}

void ed_materials(ed_app *a)
{
    A = a;
    if (dlg == NULL)
        make(a);
    if (XtIsManaged(dlg)) {
        XtUnmanageChild(dlg);
    } else {
        picked = 0;
        pick = 0;
        ed_app_panel_size(a, dlg, 0);
        XtManageChild(dlg);
        update(a, 1);
        show_cur();
    }
}

int ed_materials_shown(ed_app *a)
{
    ED_UNUSED(a);
    return dlg != NULL && XtIsManaged(dlg);
}
