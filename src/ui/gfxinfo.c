/*
 * gfxinfo.c - Debug > Graphics Info: a window of text that says what
 * the X display is, which visuals it has, which one the viewport uses,
 * and all that the 3D library in use (OpenGL, IRIS GL, PHIGS, PEX)
 * says of itself.  For reports of what a board does or does not do.
 * The text is made each time the window is shown.  Its words are the
 * libraries' own names for things (GL Vendor, Depth Bits), not
 * resources; the window's title, button and font are.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/PushB.h>
#include <Xm/Text.h>
#include "port/ed_port.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "ui/visual.h"

#define ROW   "  %-24s "
#define MAXOV 64

/* ---- the text -------------------------------------------------------- */

static void x_display(ed_app *a, ed_sbuf *b)
{
    static const char *const store[] = {
        "not useful", "when mapped", "always"
    };
    Display *d = a->dpy;
    Screen *s = ScreenOfDisplay(d, a->scr);
    Visual *dv = DefaultVisual(d, a->scr);
    char **ext;
    int *dep, n = 0, i;

    ed_sb_add(b, "X Display\n");
    ed_sb_printf(b, ROW "%s\n", "Name", DisplayString(d));
    ed_sb_printf(b, ROW "%s\n", "Server Vendor", ServerVendor(d));
    ed_sb_printf(b, ROW "%d\n", "Vendor Release", VendorRelease(d));
    ed_sb_printf(b, ROW "%d.%d\n", "X Protocol", ProtocolVersion(d),
                 ProtocolRevision(d));
    ed_sb_printf(b, ROW "%d of %d\n", "Screen", a->scr, ScreenCount(d));
    ed_sb_printf(b, ROW "%d x %d pixels, %d x %d mm\n", "Screen Size",
                 DisplayWidth(d, a->scr), DisplayHeight(d, a->scr),
                 DisplayWidthMM(d, a->scr), DisplayHeightMM(d, a->scr));
    ed_sb_printf(b, ROW "%d\n", "Root Depth", DefaultDepth(d, a->scr));
    ed_sb_printf(b, ROW "0x%lx\n", "Default Visual",
                 (unsigned long)XVisualIDFromVisual(dv));
    dep = XListDepths(d, a->scr, &n);
    if (dep != NULL) {
        ed_sb_printf(b, ROW, "Depths");
        for (i = 0; i < n; i++)
            ed_sb_printf(b, "%s%d", i > 0 ? ", " : "", dep[i]);
        ed_sb_add(b, "\n");
        XFree((char *)dep);
    }
    ed_sb_printf(b, ROW "%s first\n", "Image Byte Order",
                 ImageByteOrder(d) == LSBFirst ? "least significant"
                                               : "most significant");
    i = DoesBackingStore(s);
    ed_sb_printf(b, ROW "%s\n", "Backing Store",
                 i >= 0 && i < 3 ? store[i] : "?");
    ed_sb_printf(b, ROW "%s\n", "Save Unders",
                 DoesSaveUnders(s) ? "Yes" : "No");
    n = 0;
    ext = XListExtensions(d, &n);
    ed_sb_printf(b, "  Extensions (%d)\n", n);
    if (ext != NULL) {
        ed_sbuf w;

        ed_sb_init(&w);
        for (i = 0; i < n; i++) {
            /* a name is one word in the list: "Multi-Buffering" */
            char *p;

            for (p = ext[i]; *p != '\0'; p++)
                if (*p == ' ')
                    *p = '_';
            ed_sb_add(&w, ext[i]);
            ed_sb_add(&w, " ");
        }
        ed_sb_words(b, w.s, "    ", 76);
        ed_sb_free(&w);
        XFreeExtensionList(ext);
    }
    ed_sb_add(b, "\n");
}

/* every visual of the screen, a line each; * marks the viewport's */
static void x_visuals(ed_app *a, ed_sbuf *b)
{
    XVisualInfo tmpl, *vi;
    ed_ovl ov[MAXOV];
    int n = 0, nov, i, k;

    tmpl.screen = a->scr;
    vi = XGetVisualInfo(a->dpy, VisualScreenMask, &tmpl, &n);
    if (vi == NULL)
        return;
    nov = ed_vis_overlays(a->dpy, a->scr, ov, MAXOV);
    ed_sb_printf(b, "Visuals (%d; * the viewport's)\n", n);
    ed_sb_add(b, "    ID     Class        Depth  Colors  RGB Bits  "
              "Layer\n");
    for (i = 0; i < n; i++) {
        ed_sb_printf(b, "  %c 0x%-4lx %-12s %5d  %6d  %8d  ",
                     vi[i].visualid == a->vis.id ? '*' : ' ',
                     (unsigned long)vi[i].visualid,
                     ed_vis_class_name(vi[i].class), vi[i].depth,
                     vi[i].colormap_size, vi[i].bits_per_rgb);
        for (k = 0; k < nov && ov[k].id != vi[i].visualid; k++)
            ;
        if (k == nov) {
            ed_sb_add(b, "image planes\n");
        } else {
            ed_sb_printf(b, "%s %ld", ov[k].layer > 0 ? "overlay" :
                         ov[k].layer < 0 ? "underlay" : "image planes",
                         ov[k].layer);
            if (ov[k].ttype == 1)
                ed_sb_printf(b, ", transparent pixel %ld", ov[k].tvalue);
            else if (ov[k].ttype == 2)
                ed_sb_printf(b, ", transparent mask 0x%lx",
                             (unsigned long)ov[k].tvalue);
            ed_sb_add(b, "\n");
        }
    }
    XFree((char *)vi);
    ed_sb_add(b, "\n");
}

static void x_viewport(ed_app *a, ed_sbuf *b)
{
    const ed_visinfo *v = &a->vis;

    ed_sb_add(b, "Viewport's Visual\n");
    ed_sb_printf(b, ROW "0x%lx (%s)\n", "X Visual ID",
                 (unsigned long)v->id, v->why);
    ed_sb_printf(b, ROW "%s\n", "Class", ed_vis_class_name(v->cls));
    ed_sb_printf(b, ROW "%d\n", "Depth", v->depth);
    ed_sb_printf(b, ROW "%d\n", "Colormap Size", v->cmap_size);
    ed_sb_printf(b, ROW "%d\n", "Bits per RGB", v->visual->bits_per_rgb);
    ed_sb_printf(b, ROW "0x%lx, 0x%lx, 0x%lx\n", "Red, Green, Blue Mask",
                 v->visual->red_mask, v->visual->green_mask,
                 v->visual->blue_mask);
    ed_sb_printf(b, ROW "%s\n", "Colormap",
                 v->is_default ? "the display's (shared)" : "its own");
    ed_sb_add(b, "\n");
}

/* what the speed test found here, if it ran (speed.c keeps it) */
static void speed(ed_sbuf *b)
{
    const char *h = getenv("HOME");
    char name[1024], line[200];
    FILE *f;
    int n = 0;

    if (h == NULL || h[0] == '\0')
        return;
    ed_snprintf(name, sizeof name, "%s/.etchdown/speed", h);
    f = fopen(name, "r");
    if (f == NULL)
        return;
    ed_sb_printf(b, "\nSpeed Test (%s)\n", name);
    while (n++ < 20 && fgets(line, (int)sizeof line, f) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        ed_sb_printf(b, "  %s\n", line);
    }
    fclose(f);
}

static void report(ed_app *a, ed_sbuf *b)
{
    ed_sb_printf(b, "EtchDown %s\n\n", ED_VERSION);
    if (a->vp != NULL)
        ed_vp_gfx_info(a->vp, b);
    ed_sb_add(b, "\n");
    x_viewport(a, b);
    x_display(a, b);
    x_visuals(a, b);
    speed(b);
}

/* ---- the window ------------------------------------------------------ */

static void close_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    XtUnmanageChild((Widget)client);
}

void ed_gfx_info(ed_app *a)
{
    static Widget dlg = NULL, text = NULL;
    Widget close;
    XFontStruct *fs;
    XmFontList fl;
    ed_sbuf sb;
    Arg args[10];
    int k;

    if (dlg == NULL) {
        k = 0;
        XtSetArg(args[k], XmNautoUnmanage, False); k++;
        dlg = XmCreateFormDialog(a->top, "gfxInfo", args, k);
        k = 0;
        XtSetArg(args[k], XmNbottomAttachment, XmATTACH_FORM); k++;
        XtSetArg(args[k], XmNbottomOffset, 8); k++;
        XtSetArg(args[k], XmNleftAttachment, XmATTACH_POSITION); k++;
        XtSetArg(args[k], XmNleftPosition, 40); k++;
        XtSetArg(args[k], XmNrightAttachment, XmATTACH_POSITION); k++;
        XtSetArg(args[k], XmNrightPosition, 60); k++;
        close = XmCreatePushButton(dlg, "close", args, k);
        XtAddCallback(close, XmNactivateCallback, close_cb,
                      (XtPointer)dlg);
        XtManageChild(close);
        k = 0;
        XtSetArg(args[k], XmNeditMode, XmMULTI_LINE_EDIT); k++;
        XtSetArg(args[k], XmNeditable, False); k++;
        XtSetArg(args[k], XmNcursorPositionVisible, False); k++;
        text = XmCreateScrolledText(dlg, "text", args, k);
        /* the columns need a fixed-width font, whatever the desktop's
           scheme gives every text */
        fs = XLoadQueryFont(a->dpy, a->res.info_font);
        if (fs == NULL)
            fs = XLoadQueryFont(a->dpy, "fixed");
        if (fs != NULL) {
            fl = XmFontListCreate(fs, XmSTRING_DEFAULT_CHARSET);
            XtSetArg(args[0], XmNfontList, fl);
            XtSetValues(text, args, 1);
            XmFontListFree(fl);
        }
        k = 0;
        XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
        XtSetArg(args[k], XmNtopOffset, 8); k++;
        XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
        XtSetArg(args[k], XmNleftOffset, 8); k++;
        XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
        XtSetArg(args[k], XmNrightOffset, 8); k++;
        XtSetArg(args[k], XmNbottomAttachment, XmATTACH_WIDGET); k++;
        XtSetArg(args[k], XmNbottomWidget, close); k++;
        XtSetArg(args[k], XmNbottomOffset, 8); k++;
        XtSetValues(XtParent(text), args, k);
        XtManageChild(text);
        k = 0;
        XtSetArg(args[k], XmNdefaultButton, close); k++;
        XtSetArg(args[k], XmNcancelButton, close); k++;
        XtSetValues(dlg, args, k);
    }
    ed_sb_init(&sb);
    report(a, &sb);
    if (a->verbose)             /* -v: for a report by mail */
        fprintf(stderr, "%s", sb.s);
    XmTextSetString(text, sb.s);
    ed_sb_free(&sb);
    ed_app_panel_size(a, dlg, 1);
    XtManageChild(dlg);
}
