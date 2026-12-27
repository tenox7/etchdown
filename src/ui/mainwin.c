/*
 * mainwin.c - the main window: menu bar, work area, status bar
 * (ARCHITECTURE section 11).  Labels come from resources (app.c).
 *
 *   XmMainWindow "main"
 *   +- menuBar      File Edit View Camera Draw Tools Debug Help
 *   +- toolbar      Standard: file, edit, camera, views (toolbar.c)
 *   +- work         XmForm: the "palette" (Large Tool Set, toolbar.c)
 *   |               and the XmDrawingArea "viewport"
 *   +- status       hint label | Measurements label + XmTextField
 *
 * Menus are made from the command registry (cmd/cmd.h) and the layout
 * in cmdtab.c; check marks, sensitivity and the "Undo Line" label are
 * refreshed from it.
 *
 * Keyboard (ARCHITECTURE 8.3): the Measurements box keeps the focus, so
 * typing goes there.  Bound keys run first (keys.c); while the box holds
 * no text of the user's, that is also every plain key, and the arrows
 * lock inference axes; Enter gives the text to the tool, Esc clears it
 * or cancels the tool.
 */
#include <ctype.h>
#include <string.h>
#include <sys/utsname.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <Xm/Xm.h>
#include <Xm/MainW.h>
#include <Xm/RowColumn.h>
#include <Xm/CascadeB.h>
#include <Xm/PushB.h>
#include <Xm/ToggleB.h>
#include <Xm/Separator.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/TextF.h>
#include <Xm/DrawingA.h>
#include <Xm/MessageB.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "ui/toolbar.h"

#define MAXITEMS 192

typedef struct {
    Widget        w;
    const ed_cmd *c;
    char          label[80];    /* undo/redo: the label shown */
    Widget        casc[2];      /* the menu's and submenu's cascades */
} mitem;

static mitem items[MAXITEMS];
static int nitems;
static Widget casc_now[2];      /* add_item's menu, while they are made */
static ed_app *app;             /* Xt actions have no client data */

static void set_tb(Widget tb, int on)
{
    if (tb != NULL && (XmToggleButtonGetState(tb) ? 1 : 0) != (on ? 1 : 0))
        XmToggleButtonSetState(tb, on ? True : False, False);
}

static void set_label(mitem *it, const char *text)
{
    XmString s;
    Arg args[1];

    if (strcmp(it->label, text) == 0)
        return;
    ed_strlcpy(it->label, text, sizeof it->label);
    s = XmStringCreateLocalized((char *)text);
    XtSetArg(args[0], XmNlabelString, s);
    XtSetValues(it->w, args, 1);
    XmStringFree(s);
}

void ed_menus_refresh(ed_app *a)
{
    char buf[80];
    const char *name, *word;
    mitem *it;
    int i, redo;

    if (a->vp == NULL)
        return;                 /* still being made: ed_app_init calls us */
    ed_file_title(a);
    for (i = 0; i < nitems; i++) {
        it = &items[i];
        XtSetSensitive(it->w, ed_cmd_enabled(it->c) ? True : False);
        if (it->c->kind != ED_CMD_PUSH)
            set_tb(it->w, ed_cmd_checked(it->c));
        if (strcmp(it->c->name, "undo") == 0 ||
            strcmp(it->c->name, "redo") == 0) {
            redo = it->c->name[0] == 'r';
            name = ed_un_name(&a->model.un, redo);
            word = redo ? a->res.redo_none : a->res.undo_none;
            if (name != NULL)
                ed_snprintf(buf, sizeof buf, "%s %s", word, name);
            else
                ed_strlcpy(buf, word, sizeof buf);
            set_label(it, buf);
        }
    }
    ed_toolbars_refresh(a);
}

/* The text of an XmString, or NULL; the caller XtFree()s it.  Motif 2's
   XmStringGetLtoR on a label read back from a widget gives garbage in a
   UTF-8 locale (Open Motif 2.3): XmStringUnparse reads every segment. */
char *ed_xs_text(XmString xs)
{
    char *t = NULL;

    if (xs == NULL)
        return NULL;
#if XmVersion >= 2000
    t = (char *)XmStringUnparse(xs, NULL, XmCHARSET_TEXT, XmCHARSET_TEXT,
                                NULL, 0, XmOUTPUT_ALL);
#else
    if (!XmStringGetLtoR(xs, XmFONTLIST_DEFAULT_TAG, &t))
        t = NULL;
#endif
    return t;
}

/* A command's menu label and key ("Push/Pull  (P)"), for tooltips. */
void ed_menu_text(const ed_cmd *c, char *buf, size_t n)
{
    XmString ls = NULL, as = NULL;
    char *lt, *at;
    Arg args[2];
    int i;

    ed_strlcpy(buf, c->name, n);
    for (i = 0; i < nitems && items[i].c != c; i++)
        ;
    if (i == nitems)
        return;
    XtSetArg(args[0], XmNlabelString, &ls);
    XtSetArg(args[1], XmNacceleratorText, &as);
    XtGetValues(items[i].w, args, 2);
    lt = ed_xs_text(ls);
    at = ed_xs_text(as);
    if (lt != NULL && lt[0] != '\0')
        ed_strlcpy(buf, lt, n);
    if (at != NULL && at[0] != '\0')
        ed_snprintf(buf + strlen(buf), n - strlen(buf), "  (%s)", at);
    if (lt != NULL)
        XtFree(lt);
    if (at != NULL)
        XtFree(at);
    if (ls != NULL)
        XmStringFree(ls);
    if (as != NULL)
        XmStringFree(as);
}

/* w's label, without a "..." at the end */
static void label_of(Widget w, char *buf, size_t n)
{
    XmString ls = NULL;
    Arg args[1];
    char *t;
    size_t l;

    buf[0] = '\0';
    XtSetArg(args[0], XmNlabelString, &ls);
    XtGetValues(w, args, 1);
    t = ed_xs_text(ls);
    if (t != NULL) {
        ed_strlcpy(buf, t, n);
        XtFree(t);
    }
    if (ls != NULL)
        XmStringFree(ls);
    l = strlen(buf);
    while (l > 0 && (buf[l - 1] == '.' || buf[l - 1] == ' '))
        buf[--l] = '\0';
}

int ed_menu_path(const ed_cmd *c, char *buf, size_t n)
{
    char part[96];
    int i, k;

    for (i = 0; i < nitems && (items[i].c != c || items[i].casc[0] == NULL);
         i++)
        ;
    if (i == nitems)
        return 0;
    buf[0] = '\0';
    for (k = 0; k < 2; k++)
        if (items[i].casc[k] != NULL) {
            label_of(items[i].casc[k], part, sizeof part);
            ed_snprintf(buf + strlen(buf), n - strlen(buf), "%s > ", part);
        }
    /* Undo's label changes ("Undo Line"): the word alone */
    if (strcmp(c->name, "undo") == 0 || strcmp(c->name, "redo") == 0)
        ed_strlcpy(part, c->name[0] == 'u' ? app->res.undo_none
                                           : app->res.redo_none, sizeof part);
    else
        label_of(items[i].w, part, sizeof part);
    ed_snprintf(buf + strlen(buf), n - strlen(buf), "%s", part);
    return 1;
}

/* Each item's shortcut: its first key binding, else its first of any
   kind ("3D Mouse Top"). */
void ed_menus_keys(ed_app *a)
{
    const ed_combo *b, *show;
    char text[80];
    XmString s;
    Arg args[1];
    int i, act, k;

    if (a->keys.b == NULL)
        return;
    for (i = 0; i < nitems; i++) {
        act = ed_bind_action(items[i].c->name);
        if (act < 0)
            continue;
        show = NULL;
        for (k = 0; k < ED_BIND_SLOTS; k++) {
            b = &ED_KM_AT(&a->keys, act, k);
            if (b->src == ED_BS_KEY) {
                show = b;
                break;
            }
            if (b->src != ED_BS_NONE && show == NULL)
                show = b;
        }
        text[0] = '\0';
        if (show != NULL)
            ed_combo_label(show, text, sizeof text);
        s = XmStringCreateLocalized(text);
        XtSetArg(args[0], XmNacceleratorText, s);
        XtSetValues(items[i].w, args, 1);
        XmStringFree(s);
    }
}

static void item_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    ed_cmd_run((const ed_cmd *)client);
    ed_menus_refresh(app);
}

static void cascading_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(client);
    ED_UNUSED(call);
    ed_menus_refresh(app);
}

static void resize_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;

    ED_UNUSED(w);
    ED_UNUSED(call);
    if (a->vp != NULL)
        ed_vp_resize(a->vp);
}

/* ---- Help > About ---------------------------------------------------- */

/* The compiler, from its own macros.  Names, not words: no resource. */
static void compiler(char *buf, size_t n)
{
#if defined(__GNUC__)
    /* clang's __VERSION__ names it ("Clang 15", "Apple LLVM 15") */
#ifdef __clang__
    ed_snprintf(buf, n, "%s", __VERSION__);
#else
    ed_snprintf(buf, n, "gcc %s", __VERSION__);
#endif
#elif defined(_COMPILER_VERSION)
    int v = _COMPILER_VERSION;              /* MIPSpro 7.4.4: 744 */
    ed_snprintf(buf, n, "MIPSpro %d.%d.%d", v / 100, v / 10 % 10, v % 10);
#elif defined(__DECC_VER)
    long v = __DECC_VER;                    /* V6.5-011: 60590011 */
    ed_snprintf(buf, n, "Compaq C %ld.%ld", v / 10000000L,
                v / 100000L % 100L);
#elif defined(__sgi)
    ed_snprintf(buf, n, "SGI cc");
#elif defined(__hpux)
    ed_snprintf(buf, n, "HP C");
#elif defined(__osf__)
    ed_snprintf(buf, n, "DEC cc");
#else
    ed_snprintf(buf, n, "cc");
#endif
}

/* The build target: the make target that built it. */
static const char *target(void)
{
#if defined(OC_HPUX9)
    return "HP-UX 9";
#elif defined(OC_HPUX10)
    return "HP-UX 10";
#elif defined(OC_AIX3)
    return "AIX 3";
#elif defined(OC_AIX53)
    return "AIX 5.3";
#elif defined(OC_AIX4)
    return "AIX 4";
#elif defined(OC_IRIX4)
    return "IRIX 4";
#elif defined(OC_IRIX5)
    return "IRIX 5";
#elif defined(OC_IRIX6)
    return "IRIX 6";
#elif defined(OC_OSF1)
    return "OSF/1";
#elif defined(OC_SUNOS4)
    return "SunOS 4";
#elif defined(OC_SOLARIS)
    return "Solaris";
#elif defined(OC_LINUX)
    return "Linux";
#else
    return "Unix";
#endif
}

/* The system it runs on.  AIX puts its version in "version" and the
   release in "release" (4 and 3: AIX 4.3), and a serial number in
   "machine". */
static void system_name(char *buf, size_t n)
{
    struct utsname u;

    if (uname(&u) < 0)
        ed_snprintf(buf, n, "?");
#ifdef _AIX
    else
        ed_snprintf(buf, n, "%s %s.%s", u.sysname, u.version, u.release);
#else
    else
        ed_snprintf(buf, n, "%s %s, %s", u.sysname, u.release, u.machine);
#endif
}

void ed_about(ed_app *a)
{
    static Widget dlg = NULL;
    XmString s;
    Arg args[1];
    char buf[1024], cc[128], sys[160];

    if (dlg == NULL) {
        dlg = XmCreateInformationDialog(a->top, "about", NULL, 0);
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_CANCEL_BUTTON));
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
    }
    /* the display and what draws: Debug > Graphics Info (gfxinfo.c) */
    compiler(cc, sizeof cc);
    system_name(sys, sizeof sys);
    ed_snprintf(buf, sizeof buf, a->res.about_text, ED_VERSION, __DATE__,
                cc, target(), sys);
    s = XmStringCreateLtoR(buf, XmFONTLIST_DEFAULT_TAG);
    XtSetArg(args[0], XmNmessageString, s);
    XtSetValues(dlg, args, 1);
    XmStringFree(s);
    XtManageChild(dlg);
}

/* ---- text with Latin-1 signs ---------------------------------------- */

/* Is w's font ISO 8859-1?  HP VUE gives hp-roman8 fonts: they have no
   superscript 2 or 3, and show a y with an accent and a degree sign in
   their places.  The answer is kept for the font, not for all: a widget can have its
   own font.  A widget without a font list (a menu) says nothing. */
static int latin1(Widget w)
{
    static Font fid;            /* the font of the answer kept */
    static int known = 1;
    XmFontList fl = NULL;
    XmFontContext fc;
    XmStringCharSet tag;
    XFontStruct *fs;
    unsigned long v;
    char *n, *p;
    Arg args[1];
    int yes = 1;

    XtSetArg(args[0], XmNfontList, &fl);
    XtGetValues(w, args, 1);
    if (fl == NULL || !XmFontListInitFontContext(&fc, fl))
        return yes;
    if (XmFontListGetNextFont(fc, &tag, &fs)) {
        if (fs != NULL && fs->fid != 0 && fs->fid == fid) {
            yes = known;
        } else if (fs != NULL) {
            if (XGetFontProperty(fs, XA_FONT, &v)
                && (n = XGetAtomName(XtDisplay(w), (Atom)v)) != NULL) {
                for (p = n; *p != '\0'; p++)
                    *p = (char)tolower((unsigned char)*p);
                p = strstr(n, "-iso8859-");
                yes = p != NULL && strcmp(p, "-iso8859-1") == 0;
                XFree(n);
            }
            fid = fs->fid;
            known = yes;
        }
        XtFree(tag);
    }
    XmFontListFreeFontContext(fc);
    return yes;
}

XmString ed_ui_xmstr(Widget w, const char *s)
{
    XmString xs;
    char *t, *q;

    if (latin1(w))
        return XmStringCreateLtoR((char *)s, XmFONTLIST_DEFAULT_TAG);
    t = XtNewString(s);
    for (q = t; *q != '\0'; q++)
        if ((unsigned char)*q == 0262)
            *q = '2';
        else if ((unsigned char)*q == 0263)
            *q = '3';
    xs = XmStringCreateLtoR(t, XmFONTLIST_DEFAULT_TAG);
    XtFree(t);
    return xs;
}

/* ---- Entity Info: a small window with the selection's sizes -------- */

static Widget info_dlg, info_lbl;

static void info_update(ed_app *a)
{
    ed_sbuf b;
    XmString xs;
    Arg args[1];

    if (info_dlg == NULL || !XtIsManaged(info_dlg))
        return;
    ed_sb_init(&b);
    ed_info_text(&a->model, (const char *const *)a->res.iw, &b);
    xs = ed_ui_xmstr(info_lbl, b.s);
    XtSetArg(args[0], XmNlabelString, xs);
    XtSetValues(info_lbl, args, 1);
    XmStringFree(xs);
    ed_sb_free(&b);
}

static void info_cb(void *ctx, int what)
{
    if (what & (ED_MD_GEOM | ED_MD_MOVE | ED_MD_SEL))
        info_update((ed_app *)ctx);
}

void ed_entity_info(ed_app *a)
{
    Arg args[8];
    int n;

    if (info_dlg == NULL) {
        n = 0;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        XtSetArg(args[n], XmNnoResize, False); n++;
        info_dlg = XmCreateFormDialog(a->top, "entityInfo", args, n);
        n = 0;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
        XtSetArg(args[n], XmNalignment, XmALIGNMENT_BEGINNING); n++;
        info_lbl = XmCreateLabel(info_dlg, "infoText", args, n);
        XtManageChild(info_lbl);
        ed_md_watch(&a->model, info_cb, a);
    }
    if (XtIsManaged(info_dlg)) {
        XtUnmanageChild(info_dlg);
    } else {
        if (ed_app_panel_size(a, info_dlg, 0)) {
            n = 0;              /* the text at the top of the panel */
            XtSetArg(args[n], XmNbottomAttachment, XmATTACH_NONE); n++;
            XtSetValues(info_lbl, args, n);
        }
        XtManageChild(info_dlg);
        info_update(a);
    }
}

int ed_info_shown(ed_app *a)
{
    ED_UNUSED(a);
    return info_dlg != NULL && XtIsManaged(info_dlg);
}

/* ---- a modal yes/no question -------------------------------------- */

static int ask_answer;

static void ask_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    ask_answer = (int)(long)client;
}

int ed_app_ask(ed_app *a, int what)
{
    static Widget dlg = NULL;
    XmString xs;
    Arg args[2];
    XEvent ev;

    if (dlg == NULL) {
        XtSetArg(args[0], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL);
        dlg = XmCreateQuestionDialog(a->top, "ask", args, 1);
        XtAddCallback(dlg, XmNokCallback, ask_cb, (XtPointer)1L);
        XtAddCallback(dlg, XmNcancelCallback, ask_cb, (XtPointer)2L);
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
    }
    xs = XmStringCreateLtoR(a->res.ask[what], XmFONTLIST_DEFAULT_TAG);
    XtSetArg(args[0], XmNmessageString, xs);
    XtSetValues(dlg, args, 1);
    XmStringFree(xs);
    ask_answer = 0;
    XtManageChild(dlg);
    while (ask_answer == 0) {
        XtAppNextEvent(a->ctx, &ev);
        ed_app_modal_event(a, &ev, 0);
    }
    XtUnmanageChild(dlg);
    return ask_answer == 1;
}

/* Menus up: keys are theirs then (mnemonics), not the key map's. */
static int nposted;

static void posted_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    nposted += client != NULL ? 1 : -1;
    if (nposted < 0)
        nposted = 0;
}

static void watch_menu(Widget menu)
{
    XtAddCallback(menu, XmNmapCallback, posted_cb, (XtPointer)1);
    XtAddCallback(menu, XmNunmapCallback, posted_cb, NULL);
}

int ed_menu_posted(void)
{
    return nposted > 0;
}

/* Create a pulldown menu and its cascade button in the menu bar (or in
   another pulldown, for a submenu). */
static Widget add_menu(Widget parent, const char *name, Widget *cascade_out)
{
    Widget menu, cascade;
    char mname[64];
    Arg args[1];

    ed_snprintf(mname, sizeof mname, "%sMenu", name);
    menu = XmCreatePulldownMenu(parent, mname, NULL, 0);
    watch_menu(menu);
    XtSetArg(args[0], XmNsubMenuId, menu);
    cascade = XmCreateCascadeButton(parent, (char *)name, args, 1);
    XtAddCallback(cascade, XmNcascadingCallback, cascading_cb, NULL);
    XtManageChild(cascade);
    if (cascade_out != NULL)
        *cascade_out = cascade;
    return menu;
}

static void add_item(Widget menu, const char *name)
{
    const ed_cmd *c = ed_cmd_find(name);
    Widget w;
    Arg args[3];
    int n = 0;

    if (c == NULL || nitems == MAXITEMS) {
        ed_warn("menu item \"%s\" has no command", name);
        return;
    }
    if (c->kind == ED_CMD_PUSH) {
        w = XmCreatePushButton(menu, (char *)name, NULL, 0);
        XtAddCallback(w, XmNactivateCallback, item_cb, (XtPointer)c);
    } else {
        XtSetArg(args[n], XmNvisibleWhenOff, True); n++;
        if (c->kind == ED_CMD_RADIO) {
            XtSetArg(args[n], XmNindicatorType, XmONE_OF_MANY); n++;
        }
        w = XmCreateToggleButton(menu, (char *)name, args, n);
        XtAddCallback(w, XmNvalueChangedCallback, item_cb, (XtPointer)c);
    }
    XtManageChild(w);
    items[nitems].w = w;
    items[nitems].c = c;
    items[nitems].label[0] = '\0';
    items[nitems].casc[0] = casc_now[0];
    items[nitems].casc[1] = casc_now[1];
    nitems++;
}

/* The context menu: made on first use, from ed_ctx_layout.  Its parent
   is the status line, not an ancestor of the viewport, so the passive
   button grab Motif puts on a popup's parent does not take the
   viewport's right button. */
static Widget popup;            /* the context menu */

/* A button event in the viewport, which is no widget: a menu that is up
   gets it first.  Motif's menus hold the pointer with a grab that stops
   at each button event until the menu has seen it: without this the
   mouse is dead on the whole screen, until Escape.  Xt gives an event of
   an unknown window to the menu on top; with no menu up it only notes
   the time.  A click that closes a menu does no more than that, but
   Motif has the server send the press again (the same button and time):
   that one and the release are dropped too.  Returns 1 if the viewport
   is not to see the event. */
int ed_menu_took(XEvent *ev)
{
    static unsigned int button;         /* of the press a menu took */
    static Time when;
    XButtonEvent *be = &ev->xbutton;
    int took, mine;

    if (ev->type != ButtonPress && ev->type != ButtonRelease)
        return 0;
    took = XtDispatchEvent(ev) ? 1 : 0;
    if (ev->type == ButtonPress && popup != NULL && XtIsManaged(popup)) {
        /* Motif 1.1: the context menu knows only the right button */
        XtUnmanageChild(popup);
        took = 1;
    }
    mine = button != 0 && be->button == button;
    if (ev->type == ButtonRelease) {
        if (mine)
            button = 0;
        return took || mine;
    }
    if (took) {
        button = be->button;
        when = be->time;
        return 1;
    }
    if (mine && be->time == when)
        return 1;
    button = 0;
    return 0;
}

void ed_ctx_menu(ed_app *a, XEvent *ev)
{
    const char *const *p;
    Widget cur;

    if (popup == NULL) {
        popup = XmCreatePopupMenu(a->hint, "contextMenu", NULL, 0);
        watch_menu(popup);
        cur = popup;
        for (p = ed_ctx_layout; *p != NULL; p++)
            if (strcmp(*p, "-") == 0)
                XtManageChild(XmCreateSeparator(cur, "sep", NULL, 0));
            else if ((*p)[0] == '>')
                cur = add_menu(popup, *p + 1, NULL);
            else if (strcmp(*p, "<") == 0)
                cur = popup;
            else
                add_item(cur, *p);
        ed_menus_keys(a);
    }
    ed_menus_refresh(a);
    /* The menu's pointer grab uses Xt's last time and fails when that is
       older than the button: ed_menu_took() has told Xt this one's. */
    XmMenuPosition(popup, &ev->xbutton);
    XtManageChild(popup);
}

/* ed_menu_layout: a menu name, its items ("-" a separator, ">name" a
   submenu whose items run to "<"), NULL; a NULL menu name ends it. */
static Widget create_menubar(ed_app *a)
{
    const char *const *p = ed_menu_layout;
    Widget mb, menu, cur, cascade, help = NULL;
    Arg args[1];

    mb = XmCreateMenuBar(a->mainw, "menuBar", NULL, 0);
    while (*p != NULL) {
        menu = add_menu(mb, *p, &cascade);
        if (strcmp(*p, "help") == 0)
            help = cascade;
        cur = menu;
        casc_now[0] = cascade;
        casc_now[1] = NULL;
        for (p++; *p != NULL; p++) {
            if (strcmp(*p, "-") == 0)
                XtManageChild(XmCreateSeparator(cur, "sep", NULL, 0));
            else if ((*p)[0] == '>')
                cur = add_menu(menu, *p + 1, &casc_now[1]);
            else if (strcmp(*p, "<") == 0) {
                cur = menu;
                casc_now[1] = NULL;
            }
            else if (strcmp(*p, "*printers") == 0)
                ed_printer_menu(a, cur);
            else
                add_item(cur, *p);
        }
        p++;
    }
    casc_now[0] = casc_now[1] = NULL;      /* the context menu's: none */
    if (help != NULL) {
        XtSetArg(args[0], XmNmenuHelpWidget, help);
        XtSetValues(mb, args, 1);
    }
    XtManageChild(mb);
    return mb;
}

static Widget create_work(ed_app *a)
{
    Widget work;
    Arg args[6];
    int n;

    work = XmCreateForm(a->mainw, "work", NULL, 0);
    n = 0;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNtraversalOn, False); n++;
    a->da = XmCreateDrawingArea(work, "viewport", args, n);
    XtAddCallback(a->da, XmNresizeCallback, resize_cb, (XtPointer)a);
    XtManageChild(a->da);
    ed_toolbar_palette(a, work, a->da);
    XtManageChild(work);
    return work;
}

/* ---- the Measurements box ------------------------------------------- */

static void vcb_set(ed_app *a, const char *text)
{
    a->vcb_prog = 1;
    XmTextFieldSetString(a->vcb, (char *)text);
    XmTextFieldSetInsertionPosition(a->vcb, (XmTextPosition)strlen(text));
    a->vcb_prog = 0;
}

/* With none of the user's text in the box, a letter or Space is a key
   (keys.c ran it, if it is bound), not text. */
static void vcb_verify(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;
    XmTextVerifyCallbackStruct *cbs = (XmTextVerifyCallbackStruct *)call;
    int ch;

    ED_UNUSED(w);
    if (a->vcb_prog || a->vcb_user)
        return;
    if (cbs->text != NULL && cbs->text->length == 1) {
        ch = (unsigned char)cbs->text->ptr[0];
        if (isalpha(ch) || ch == ' ') {
            cbs->doit = False;
            return;
        }
    }
    a->vcb_user = 1;            /* a paste, or an edit of the shown value */
}

static void vcb_enter(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;
    char *s = XmTextFieldGetString(w), keep[128];

    ED_UNUSED(call);
    if (a->vcb_user && s != NULL && s[0] != '\0' && a->vp != NULL) {
        ed_strlcpy(keep, s, sizeof keep);
        a->vcb_user = 0;            /* the tool's text may show again */
        if (!ed_vp_vcb(a->vp, keep))
            vcb_set(a, keep);       /* not taken: it shows, the next key
                                       replaces it (or picks a tool) */
    }
    XtFree(s);
}

/* Runs before the text field's own key handling (XtListHead): the
   first character typed replaces the value the tool shows. */
static void vcb_key(Widget w, XtPointer client, XEvent *ev, Boolean *cont)
{
    ed_app *a = (ed_app *)client;
    char buf[8];
    KeySym ks = NoSymbol;
    int n, ch;

    ED_UNUSED(w);
    ED_UNUSED(cont);
    if (ev->type != KeyPress)
        return;
    n = XLookupString(&ev->xkey, buf, (int)sizeof buf, &ks, NULL);
    ch = n == 1 ? (unsigned char)buf[0] : 0;
    if (!a->vcb_user && ch > ' ' && ch < 127 && !isalpha(ch) &&
        !(ev->xkey.state & (ControlMask | ed_keys_alt()))) {
        vcb_set(a, "");
        a->vcb_user = 1;
        return;
    }
    if (ks != XK_Escape)
        return;
    if (a->vcb_user) {
        a->vcb_user = 0;            /* Esc clears what was typed */
        vcb_set(a, "");
        if (a->vp != NULL)
            ed_vp_changed(a->vp);
    } else if (a->vp != NULL) {
        ed_vp_escape(a->vp);
    }
}

static void act_arrow(Widget w, XEvent *ev, String *params, Cardinal *np)
{
    char d = (*np > 0) ? params[0][0] : 'r';

    if (app->vcb_user) {            /* editing: the arrows move the caret */
        if (d == 'l')
            XtCallActionProc(w, "backward-character", ev, NULL, 0);
        else if (d == 'r')
            XtCallActionProc(w, "forward-character", ev, NULL, 0);
        return;
    }
    if (app->vp != NULL)
        ed_vp_key(app->vp, d == 'r' ? ED_TK_RIGHT : d == 'l' ? ED_TK_LEFT :
                           d == 'u' ? ED_TK_UP : ED_TK_DOWN);
}

static XtActionsRec actions[] = {
    { "edArrow", act_arrow }
};

static char vcb_trans[] =
    "<Key>osfLeft: edArrow(l)\n"
    "<Key>osfRight: edArrow(r)\n"
    "<Key>osfUp: edArrow(u)\n"
    "<Key>osfDown: edArrow(d)";

void ed_app_vcb(ed_app *a, int label, const char *text)
{
    static int shown_label = -1;
    XmString s;
    Arg args[1];
    char *cur;

    if (label != shown_label && label >= 0 && label < ED_VL_COUNT) {
        shown_label = label;
        s = XmStringCreateLocalized(a->res.vl[label]);
        XtSetArg(args[0], XmNlabelString, s);
        XtSetValues(a->vcb_label, args, 1);
        XmStringFree(s);
    }
    if (a->vcb_user)
        return;                     /* never over what the user types */
    cur = XmTextFieldGetString(a->vcb);
    if (cur == NULL || strcmp(cur, text) != 0)
        vcb_set(a, text);
    XtFree(cur);
}

static Widget create_status(ed_app *a)
{
    Widget status;
    Arg args[8];
    int n;

    status = XmCreateForm(a->mainw, "status", NULL, 0);

    n = 0;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
#if XmVersion >= 1002           /* Motif 1.1: the box gives the height */
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
#endif
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_FORM); n++;
    a->vcb = XmCreateTextField(status, "vcb", args, n);
    XtInsertEventHandler(a->vcb, KeyPressMask, False, vcb_key, (XtPointer)a,
                         XtListHead);
    XtAddCallback(a->vcb, XmNmodifyVerifyCallback, vcb_verify, (XtPointer)a);
    XtAddCallback(a->vcb, XmNactivateCallback, vcb_enter, (XtPointer)a);
    XtOverrideTranslations(a->vcb, XtParseTranslationTable(vcb_trans));
    XtManageChild(a->vcb);

    n = 0;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNrightWidget, a->vcb); n++;
    XtSetArg(args[n], XmNrightOffset, 4); n++;
    XtSetArg(args[n], XmNrecomputeSize, False); n++;
    a->vcb_label = XmCreateLabel(status, "vcbLabel", args, n);
    XtManageChild(a->vcb_label);

    n = 0;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNrightWidget, a->vcb_label); n++;
    XtSetArg(args[n], XmNrightOffset, 8); n++;
    XtSetArg(args[n], XmNalignment, XmALIGNMENT_BEGINNING); n++;
    /* fixed width: text changes must not relayout the window */
    XtSetArg(args[n], XmNrecomputeSize, False); n++;
    a->hint = XmCreateLabel(status, "hint", args, n);
    XtManageChild(a->hint);

    XtManageChild(status);
    return status;
}

#if XmVersion < 1002
/* Motif 1.1: a Form does not count the height of a child that it holds
   at its top and at its bottom.  The work area came out as high as the
   tool palette only, and the status line 1 pixel high (create_status
   has the other half).  The main window is as wide as its work area,
   not as its toolbar. */
static void work_size(Widget work, Widget tb)
{
    WidgetList ch = NULL;
    Cardinal n = 0, i;
    Dimension w = 0, h = 0, cw, chh, tw = 0;
    Arg args[2];

    XtVaGetValues(work, XmNchildren, &ch, XmNnumChildren, &n, NULL);
    for (i = 0; i < n; i++) {
        if (!XtIsManaged(ch[i]))
            continue;
        cw = chh = 0;
        XtVaGetValues(ch[i], XmNwidth, &cw, XmNheight, &chh, NULL);
        w += cw;                        /* the palette, the viewport */
        if (chh > h)
            h = chh;
    }
    XtVaGetValues(tb, XmNwidth, &tw, NULL);
    if (tw > w)
        w = tw;
    XtSetArg(args[0], XmNwidth, w);
    XtSetArg(args[1], XmNheight, h);
    XtSetValues(work, args, 2);
}
#endif

void ed_mainwin_create(ed_app *a)
{
    Widget mb, tb, work, status;
    Arg args[1];

    app = a;
    XtAppAddActions(a->ctx, actions, XtNumber(actions));
    ed_cmds_init(a);
    ed_keys_init(a);
    a->mainw = XmCreateMainWindow(a->top, "main", NULL, 0);
    mb = create_menubar(a);
    tb = ed_toolbar_top(a, a->mainw);
    work = create_work(a);
    status = create_status(a);
    XmMainWindowSetAreas(a->mainw, mb, tb, (Widget)NULL, (Widget)NULL,
                         work);
    /* the Large Tool Set: the drawing tools are only there (UX_SPEC 2) */
    ed_toolbar_show(a, ED_TB_PALETTE, 1);
#if XmVersion < 1002
    work_size(work, tb);
#endif
    XtSetArg(args[0], XmNmessageWindow, status);
    XtSetValues(a->mainw, args, 1);
    ed_keys_install(a);
    ed_menus_keys(a);
    XtManageChild(a->mainw);
}
