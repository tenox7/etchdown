/*
 * keyspage.c - Edit > Preferences > Keys and Buttons: what every action
 * is bound to (cmd/bind.h).  A preset to start from; the actions in a
 * list with their two combinations; for the one selected, a row per
 * combination: two modifiers and a key or button from menus, or
 * Capture, which takes the next key, click or 3D mouse button.  A
 * combination another action has moves after a question.  The page
 * works on a copy; OK and Apply put it in use (prefs.c).
 *
 * The key menu has a submenu per kind of key: Motif 1.2's option menus
 * do not scroll, and there are some 150 keys and buttons.
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <Xm/Xm.h>
#include <Xm/RowColumn.h>
#include <Xm/CascadeB.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include <Xm/TextF.h>
#include <Xm/MessageB.h>
#include <Xm/MenuShell.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "cmd/bind.h"
#include "ui/app.h"
#include "ui/pages.h"

#define NOTHER 16               /* captured keys the menus do not list */

typedef struct {
    Widget mod[2];              /* option menus */
    Widget modb[2][5];          /* their buttons: none Ctrl Alt Shift
                                   Super */
    Widget key;                 /* option menu */
    Widget key_none;
    Widget other;               /* the Other submenu */
    ed_combo want;              /* what the row shows */
} krow;

static ed_app *app;
static ed_keymap work;          /* the page's copy */
static Widget w_list, w_find, w_action, w_note, w_preset;
static Widget w_presetb[ED_KP_COUNT];
static krow rows[ED_BIND_SLOTS];
static int *order, norder;      /* actions in list order */
static int *shown, nshown;      /* the list's lines: actions */
static int cur = -1;            /* the action selected */
static unsigned long others[NOTHER];
static int nothers;

static const int mod_bits[5] = { 0, ED_KM_CTRL, ED_KM_ALT, ED_KM_SHIFT,
                                 ED_KM_SUPER };
static const char *const mod_names[5] = { "mod_none", "mod_ctrl", "mod_alt",
                                          "mod_shift", "mod_super" };
static const char *const group_names[ED_KG_COUNT] = {
    "kg_letter", "kg_digit", "kg_fkey", "kg_edit", "kg_punct", "kg_keypad",
    "kg_mouse", "kg_ndof"
};

/* a note or a question: its words are EtchDown.keysText.<name> */
static const char *text(const char *name)
{
    return ed_keys_text(app, name, "");
}

/* The note line keeps its height when empty (a space), so the dialog
   does not grow at its first note. */
static void note(const char *s)
{
    XmString x = XmStringCreateLocalized((char *)(*s ? s : " "));
    Arg args[1];

    XtSetArg(args[0], XmNlabelString, x);
    XtSetValues(w_note, args, 1);
    XmStringFree(x);
}

static void set_label(Widget w, const char *s)
{
    XmString x = XmStringCreateLocalized((char *)s);
    Arg args[1];

    XtSetArg(args[0], XmNlabelString, x);
    XtSetValues(w, args, 1);
    XmStringFree(x);
}

/* ---- the list ------------------------------------------------------- */

/* the actions in the menus' order, then the others */
static void make_order(void)
{
    const char *const *p;
    int n = ed_bind_nactions(), i, act, k;
    char *seen;

    if (order != NULL)
        return;
    order = (int *)ed_malloc(sizeof(int) * (size_t)n);
    shown = (int *)ed_malloc(sizeof(int) * (size_t)n);
    seen = (char *)ed_malloc((size_t)n);
    memset(seen, 0, (size_t)n);
    norder = 0;
    for (p = ed_menu_layout; *p != NULL || p[1] != NULL; p++) {
        if (*p == NULL)
            continue;                   /* the end of a menu */
        act = ed_bind_action(*p);
        if (act >= 0 && !seen[act] && ed_cmd_at(act) != NULL) {
            char buf[8];

            if (!ed_menu_path(ed_cmd_at(act), buf, sizeof buf))
                continue;               /* a menu's own name */
            seen[act] = 1;
            order[norder++] = act;
        }
    }
    for (k = 0; k < 2; k++)             /* commands, then mouse actions */
        for (i = 0; i < n; i++)
            if (!seen[i] && (ed_bind_mouse_action(i) >= 0) == k) {
                seen[i] = 1;
                order[norder++] = i;
            }
    ed_free(seen);
}

static void line(int act, char *buf, size_t n)
{
    char l[64], b0[40], b1[40];

    ed_keys_action_label(app, act, l, sizeof l);
    ed_combo_label(&ED_KM_AT(&work, act, 0), b0, sizeof b0);
    ed_combo_label(&ED_KM_AT(&work, act, 1), b1, sizeof b1);
    ed_snprintf(buf, n, "%-40.40s %-22.22s %s", l, b0, b1);
}

static int has(const char *hay, const char *needle)
{
    size_t i, j;

    for (i = 0; hay[i] != '\0'; i++) {
        for (j = 0; needle[j] != '\0' &&
             tolower((unsigned char)hay[i + j]) ==
             tolower((unsigned char)needle[j]); j++)
            ;
        if (needle[j] == '\0')
            return 1;
    }
    return needle[0] == '\0';
}

static void fill_list(void)
{
    char buf[160], *find;
    XmString *items;
    Arg args[2];
    int i, sel = -1;

    find = XmTextFieldGetString(w_find);
    items = (XmString *)ed_malloc(sizeof(XmString) * (size_t)(norder + 1));
    nshown = 0;
    for (i = 0; i < norder; i++) {
        line(order[i], buf, sizeof buf);
        if (find != NULL && !has(buf, find))
            continue;
        if (order[i] == cur)
            sel = nshown;
        items[nshown] = XmStringCreateLocalized(buf);
        shown[nshown++] = order[i];
    }
    XtSetArg(args[0], XmNitems, items);
    XtSetArg(args[1], XmNitemCount, nshown);
    XtSetValues(w_list, args, 2);
    for (i = 0; i < nshown; i++)
        XmStringFree(items[i]);
    ed_free(items);
    if (find != NULL)
        XtFree(find);
    if (sel >= 0) {
        XmListSelectPos(w_list, sel + 1, False);
        XmListSetPos(w_list, sel > 3 ? sel - 3 : 1);
    }
}

/* one line again, the selection kept */
static void refresh_line(int act)
{
    char buf[160];
    XmString x;
    int i;

    for (i = 0; i < nshown && shown[i] != act; i++)
        ;
    if (i == nshown)
        return;
    line(act, buf, sizeof buf);
    x = XmStringCreateLocalized(buf);
    XmListReplaceItemsPos(w_list, &x, 1, i + 1);
    XmStringFree(x);
    if (act == cur)
        XmListSelectPos(w_list, i + 1, False);
}

/* ---- the rows ------------------------------------------------------- */

static void show_row(int slot)
{
    krow *r = &rows[slot];
    char buf[64];
    int m = r->want.src == ED_BS_NONE ? 0 : r->want.mods, i, k = 0;
    Arg args[1];

    for (i = 0; i < 2; i++)
        XtSetSensitive(r->mod[i], cur >= 0);
    XtSetSensitive(r->key, cur >= 0);
    /* the modifiers in menu order: the first into the first menu */
    for (i = 1; i < 5 && k < 2; i++)
        if (m & mod_bits[i]) {
            XtSetArg(args[0], XmNmenuHistory, r->modb[k][i]);
            XtSetValues(r->mod[k], args, 1);
            k++;
        }
    for (; k < 2; k++) {
        XtSetArg(args[0], XmNmenuHistory, r->modb[k][0]);
        XtSetValues(r->mod[k], args, 1);
    }
    XtSetArg(args[0], XmNmenuHistory, r->key_none);
    XtSetValues(r->key, args, 1);
    if (r->want.src == ED_BS_NONE) {
        ed_snprintf(buf, sizeof buf, "%s", text("keyNone"));
    } else {
        ed_combo c = r->want;

        c.mods = 0;
        ed_combo_label(&c, buf, sizeof buf);
    }
    set_label(XmOptionButtonGadget(r->key), buf);
}

static void show_action(void)
{
    char buf[96];
    int s;

    if (cur >= 0)
        ed_keys_action_label(app, cur, buf, sizeof buf);
    else
        ed_snprintf(buf, sizeof buf, " ");     /* a line's height */
    set_label(w_action, buf);
    for (s = 0; s < ED_BIND_SLOTS; s++) {
        if (cur >= 0)
            rows[s].want = ED_KM_AT(&work, cur, s);
        else
            rows[s].want.src = ED_BS_NONE;
        show_row(s);
    }
}

static void answer_cb(Widget w, XtPointer client, XtPointer call)
{
    XmAnyCallbackStruct *cbs = (XmAnyCallbackStruct *)call;

    ED_UNUSED(w);
    *(int *)client = cbs->reason == XmCR_OK ? 1 : 2;
}

/* a modal question; yes is the button named ("move", "replace");
   1: yes */
static int ask(const char *q, const char *yes)
{
    static Widget dlg;
    static int answer;
    XmString x;
    Arg args[1];
    XEvent ev;

    if (dlg == NULL) {
        dlg = XmCreateQuestionDialog(app->top, "keysAsk", NULL, 0);
        XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
        XtAddCallback(dlg, XmNokCallback, answer_cb,
                      (XtPointer)&answer);
        XtAddCallback(dlg, XmNcancelCallback, answer_cb,
                      (XtPointer)&answer);
        XtSetArg(args[0], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL);
        XtSetValues(dlg, args, 1);
    }
    x = XmStringCreateLtoR((char *)q, XmFONTLIST_DEFAULT_TAG);
    XtSetArg(args[0], XmNmessageString, x);
    XtSetValues(dlg, args, 1);
    XmStringFree(x);
    x = XmStringCreateLocalized((char *)text(yes));
    XtSetArg(args[0], XmNokLabelString, x);
    XtSetValues(dlg, args, 1);
    XmStringFree(x);
    answer = 0;
    XtManageChild(dlg);
    while (answer == 0) {
        XtAppNextEvent(app->ctx, &ev);
        ed_app_modal_event(app, &ev, 0);
    }
    XtUnmanageChild(dlg);
    return answer == 1;
}

/* The row's combination into the map, if it may be. */
/* The row shows again what the slot has, after a choice not taken. */
static void unwant(int slot)
{
    rows[slot].want = ED_KM_AT(&work, cur, slot);
    show_row(slot);
}

static void commit(int slot)
{
    ed_combo c = rows[slot].want;
    char what[64], other[96], me[96], q[400];
    int why, oth, os = 0;

    if (cur < 0)
        return;
    note("");
    why = ed_combo_refused(&c, cur);
    if (why != ED_CR_OK) {
        static const char *const names[] = { "", "refTyping", "refFixed",
                                             "refTool", "refMouse",
                                             "refMods" };
        ed_combo_label(&c, what, sizeof what);
        ed_snprintf(q, sizeof q, text(names[why]), what);
        note(q);
        unwant(slot);
        return;
    }
    if (ed_combo_eq(&c, &ED_KM_AT(&work, cur, slot)))
        return;
    oth = c.src != ED_BS_NONE ? ed_km_find(&work, &c, &os) : -1;
    if (oth >= 0 && oth != cur) {
        ed_combo_label(&c, what, sizeof what);
        ed_keys_action_label(app, oth, other, sizeof other);
        ed_keys_action_label(app, cur, me, sizeof me);
        ed_snprintf(q, sizeof q, text("askMove"), what, other, me);
        if (!ask(q, "move")) {
            ed_snprintf(q, sizeof q, text("notMoved"), what, other);
            note(q);
            unwant(slot);
            return;
        }
    }
    ed_km_put(&work, cur, slot, &c);
    if (oth >= 0 && oth != cur) {
        ed_snprintf(q, sizeof q, text("moved"), what, other);
        note(q);
        refresh_line(oth);
    }
    /* the other slot may have held it */
    rows[1 - slot].want = ED_KM_AT(&work, cur, 1 - slot);
    show_row(1 - slot);
    refresh_line(cur);
}

/* A menu's choice goes in once the menus are down: the question that
   may come (commit) must not meet their pointer grab.  A key chosen in
   a submenu of the option menu leaves its pulldown up (Motif): down it
   goes. */
static int later_slot = -1;
static Widget later_shell;

static void later(XtPointer client, XtIntervalId *id)
{
    int slot = later_slot;
    XWindowAttributes wa;

    ED_UNUSED(client);
    ED_UNUSED(id);
    later_slot = -1;
    if (later_shell != NULL && XtIsRealized(later_shell)
        && XGetWindowAttributes(XtDisplay(later_shell),
                                XtWindow(later_shell), &wa)
        && wa.map_state != IsUnmapped)
        /* no event: Motif skips one it has seen, and this one it has */
        XtCallActionProc(later_shell, "MenuShellPopdownDone", NULL,
                         NULL, 0);
    later_shell = NULL;
    if (slot >= 0) {
        show_row(slot);
        commit(slot);
    }
}

static void commit_later(Widget option, XEvent *ev, int slot)
{
    Widget menu = NULL;
    Arg args[1];

    /* the option menu's own pulldown, once Motif is done with the
       choice: what is still up of it comes down then */
    XtSetArg(args[0], XmNsubMenuId, &menu);
    XtGetValues(option, args, 1);
    later_shell = NULL;
    if (ev != NULL && menu != NULL && XmIsMenuShell(XtParent(menu)))
        later_shell = XtParent(menu);
    later_slot = slot;
    XtAppAddTimeOut(app->ctx, 0, later, NULL);
}

static void mod_cb(Widget w, XtPointer client, XtPointer call)
{
    int v = (int)(long)client, slot = v >> 8, which = v >> 4 & 15,
        bit = v & 15, other, k;
    krow *r = &rows[slot];
    Widget h = NULL;
    Arg args[1];

    ED_UNUSED(w);
    /* the two menus' modifiers */
    XtSetArg(args[0], XmNmenuHistory, &h);
    XtGetValues(r->mod[1 - which], args, 1);
    other = 0;
    for (k = 0; k < 5; k++)
        if (r->modb[1 - which][k] == h)
            other = mod_bits[k];
    r->want.mods = mod_bits[bit] | other;
    if (r->want.src != ED_BS_NONE)
        commit_later(r->mod[which],
                     ((XmAnyCallbackStruct *)call)->event, slot);
}

static void key_cb(Widget w, XtPointer client, XtPointer call)
{
    int v = (int)(long)client, slot = v >> 12, i = v & 0xfff;
    krow *r = &rows[slot];
    const ed_bind_key *k;
    ed_combo c;
    Widget h = NULL;
    Arg args[1];
    int m, j, b;

    ED_UNUSED(w);
    c.mods = 0;
    if (i == 0) {
        c.src = ED_BS_NONE;
        c.code = 0;
    } else if (i <= ed_bind_nkeys()) {
        k = ed_bind_key_at(i - 1);
        c = k->c;
    } else {
        c.src = ED_BS_KEY;
        c.code = others[i - 1 - ed_bind_nkeys()];
    }
    /* the modifiers the menus show */
    m = 0;
    for (j = 0; j < 2; j++) {
        XtSetArg(args[0], XmNmenuHistory, &h);
        XtGetValues(r->mod[j], args, 1);
        for (b = 0; b < 5; b++)
            if (r->modb[j][b] == h)
                m |= mod_bits[b];
    }
    c.mods = c.src != ED_BS_NONE ? m : 0;
    r->want = c;
    commit_later(r->key, ((XmAnyCallbackStruct *)call)->event, slot);
}

static Widget leaf(Widget menu, const char *label, int slot, int i)
{
    Widget b = XmCreatePushButton(menu, "key", NULL, 0);

    set_label(b, label);
    XtAddCallback(b, XmNactivateCallback, key_cb,
                  (XtPointer)(long)(slot << 12 | i));
    XtManageChild(b);
    return b;
}

/* a key the menus lack (captured): into Other */
static void add_other(unsigned long ks)
{
    ed_combo c;
    char buf[64];
    int i, s;

    for (i = 0; i < nothers; i++)
        if (others[i] == ks)
            return;
    for (i = 0; i < ed_bind_nkeys(); i++)
        if (ed_bind_key_at(i)->c.src == ED_BS_KEY &&
            ed_bind_key_at(i)->c.code == ks)
            return;
    if (nothers == NOTHER)
        return;
    others[nothers] = ks;
    c.src = ED_BS_KEY;
    c.mods = 0;
    c.code = ks;
    ed_combo_label(&c, buf, sizeof buf);
    for (s = 0; s < ED_BIND_SLOTS; s++)
        leaf(rows[s].other, buf, s, ed_bind_nkeys() + 1 + nothers);
    nothers++;
}

/* ---- Capture -------------------------------------------------------- */

static void capture(int slot)
{
    Window win = XtWindow(w_list);
    XEvent ev;
    ed_combo c;
    int done = 0, nb;

    if (cur < 0)
        return;
    note(text("capture"));
    XFlush(app->dpy);
    if (XGrabKeyboard(app->dpy, win, False, GrabModeAsync, GrabModeAsync,
                      CurrentTime) != GrabSuccess) {
        note(text("noGrab"));
        return;
    }
    XGrabPointer(app->dpy, win, False, ButtonPressMask | ButtonReleaseMask,
                 GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    ed_keys_capture(1);
    c.src = ED_BS_NONE;
    while (!done) {
        /* a 3D mouse button (m3d.c); it wakes us with a ClientMessage */
        if ((nb = ed_keys_captured()) > 0) {
            c.src = ED_BS_NDOF;
            c.code = (unsigned long)nb;
            c.mods = 0;
            done = 1;
            break;
        }
        XtAppNextEvent(app->ctx, &ev);
        if (ev.type == KeyPress) {
            ed_keys_of_event(&ev.xkey, &c);
            if (c.src == ED_BS_NONE)
                continue;                   /* a modifier alone */
            if (c.code == XK_Escape && c.mods == 0)
                c.src = ED_BS_NONE;
            done = c.src != ED_BS_NONE ? 1 : 2;
        } else if (ev.type == ButtonPress) {
            c.src = ED_BS_BUTTON;
            c.code = ev.xbutton.button;
            c.mods = ed_keys_mods(ev.xbutton.state);
            done = 1;
        } else if (ev.type != KeyRelease && ev.type != ButtonRelease) {
            ed_app_modal_event(app, &ev, 1);
        }
    }
    ed_keys_capture(0);
    XUngrabPointer(app->dpy, CurrentTime);
    XUngrabKeyboard(app->dpy, CurrentTime);
    if (done == 2) {
        note("");
        return;
    }
    if (c.src == ED_BS_KEY)
        add_other(c.code);
    rows[slot].want = c;
    show_row(slot);
    commit(slot);
}

static void capture_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    capture((int)(long)client);
}

static void clear_cb(Widget w, XtPointer client, XtPointer call)
{
    int slot = (int)(long)client;

    ED_UNUSED(w);
    ED_UNUSED(call);
    if (cur < 0)
        return;
    rows[slot].want.src = ED_BS_NONE;
    rows[slot].want.mods = 0;
    show_row(slot);
    commit(slot);
}

static void list_cb(Widget w, XtPointer client, XtPointer call)
{
    XmListCallbackStruct *cbs = (XmListCallbackStruct *)call;
    int i = cbs->item_position - 1;

    ED_UNUSED(w);
    ED_UNUSED(client);
    cur = i >= 0 && i < nshown ? shown[i] : -1;
    note("");
    show_action();
}

static void find_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(client);
    ED_UNUSED(call);
    fill_list();
}

static void preset_cb(Widget w, XtPointer client, XtPointer call)
{
    int p = (int)(long)client;
    char q[300], name[80];
    XmString x = NULL;
    Arg args[1];

    ED_UNUSED(call);
    if (p == work.preset)
        return;
    /* the preset's name as its menu item says it */
    XtSetArg(args[0], XmNlabelString, &x);
    XtGetValues(w, args, 1);
    ed_strlcpy(name, ed_kp_names[p], sizeof name);
    if (x != NULL) {
        char *t = ed_xs_text(x);

        if (t != NULL) {
            ed_strlcpy(name, t, sizeof name);
            XtFree(t);
        }
        XmStringFree(x);
    }
    ed_snprintf(q, sizeof q, text("askPreset"), name);
    if (ask(q, "replace")) {
        ed_km_preset(&work, p);
        fill_list();
        show_action();
        note("");
        return;
    }
    XtSetArg(args[0], XmNmenuHistory, w_presetb[work.preset]);
    XtSetValues(w_preset, args, 1);
}

/* ---- building ------------------------------------------------------- */

static Widget optmenu(Widget parent, const char *name, Widget *pull)
{
    Widget m;
    Arg args[1];
    char nm[64];

    ed_snprintf(nm, sizeof nm, "%sPulldown", name);
    *pull = XmCreatePulldownMenu(parent, nm, NULL, 0);
    XtSetArg(args[0], XmNsubMenuId, *pull);
    m = XmCreateOptionMenu(parent, (char *)name, args, 1);
    XtManageChild(m);
    return m;
}

/* The list's columns need a fixed-width font.  It has a resource of its
   own (keyListFont): a desktop's scheme (SGI's) sets every list's
   fontList, and over a plain fontList resource it wins. */
#if defined(__sgi)
#define LIST_FONT "-adobe-courier-medium-r-normal--14-*-*-*-m-*-iso8859-1"
#else
#define LIST_FONT "fixed"
#endif

static void list_font(Widget list)
{
    const char *tries[2];
    char name[96], *type = NULL;
    XrmValue v;
    XFontStruct *fs = NULL;
    XmFontList fl;
    Arg args[1];
    int i;

    ed_snprintf(name, sizeof name, "%s.keyListFont", XtName(app->top));
    tries[0] = LIST_FONT;
    tries[1] = "fixed";
    if (XrmGetResource(XtDatabase(app->dpy), name, "EtchDown.KeyListFont",
                       &type, &v) && v.addr != NULL && *(char *)v.addr)
        tries[0] = (const char *)v.addr;
    for (i = 0; i < 2 && fs == NULL; i++)
        fs = XLoadQueryFont(app->dpy, tries[i]);
    if (fs == NULL)
        return;
    fl = XmFontListCreate(fs, XmSTRING_DEFAULT_CHARSET);
    XtSetArg(args[0], XmNfontList, fl);
    XtSetValues(list, args, 1);
    XmFontListFree(fl);
}

static void build_row(ed_pages *pg, Widget f, int slot)
{
    krow *r = &rows[slot];
    Widget row, pull, sub, casc, b;
    const ed_bind_key *k;
    char buf[64];
    Arg args[3];
    int i, j, g, n;

    row = ed_pg_row(pg, f, slot == 0 ? "primaryLabel" : "alternateLabel");
    for (j = 0; j < 2; j++) {
        r->mod[j] = optmenu(row, "mod", &pull);
        for (i = 0; i < 5; i++) {
            b = XmCreatePushButton(pull, (char *)mod_names[i], NULL, 0);
            XtAddCallback(b, XmNactivateCallback, mod_cb,
                          (XtPointer)(long)(slot << 8 | j << 4 | i));
            XtManageChild(b);
            r->modb[j][i] = b;
        }
    }
    r->key = optmenu(row, "key", &pull);
    r->key_none = XmCreatePushButton(pull, "key_none", NULL, 0);
    XtAddCallback(r->key_none, XmNactivateCallback, key_cb,
                  (XtPointer)(long)(slot << 12));
    XtManageChild(r->key_none);
    for (g = 0; g <= ED_KG_COUNT; g++) {
        for (n = 0, i = 0; i < ed_bind_nkeys(); i++)
            if (ed_bind_key_at(i)->group == g)
                n++;
        i = 0;
        XtSetArg(args[i], XmNpacking, XmPACK_COLUMN); i++;
        XtSetArg(args[i], XmNnumColumns, n > 18 ? 2 : 1); i++;
        sub = XmCreatePulldownMenu(pull, "keyGroup", args, i);
        XtSetArg(args[0], XmNsubMenuId, sub);
        casc = XmCreateCascadeButton(pull, g < ED_KG_COUNT ?
                                     (char *)group_names[g] : "kg_other",
                                     args, 1);
        XtManageChild(casc);
        if (g == ED_KG_COUNT) {
            r->other = sub;
            continue;
        }
        for (i = 0; i < ed_bind_nkeys(); i++) {
            k = ed_bind_key_at(i);
            if (k->group != g)
                continue;
            ed_combo_label(&k->c, buf, sizeof buf);
            leaf(sub, buf, slot, i + 1);
        }
    }
    b = XmCreatePushButton(row, "capture", NULL, 0);
    XtAddCallback(b, XmNactivateCallback, capture_cb, (XtPointer)(long)slot);
    XtManageChild(b);
    b = XmCreatePushButton(row, "clear", NULL, 0);
    XtAddCallback(b, XmNactivateCallback, clear_cb, (XtPointer)(long)slot);
    XtManageChild(b);
}

void ed_kp_build(ed_app *a, ed_pages *pg, Widget page)
{
    Widget f, r, pull, b;
    Arg args[6];
    int i, k;

    app = a;
    make_order();
    ed_km_init(&work);

    f = ed_pg_frame(pg, page, "keysPreset");
    r = ed_pg_row(pg, f, "presetLabel");
    w_preset = optmenu(r, "preset", &pull);
    for (i = 0; i < ED_KP_COUNT; i++) {
        b = XmCreatePushButton(pull, (char *)ed_kp_names[i], NULL, 0);
        XtAddCallback(b, XmNactivateCallback, preset_cb, (XtPointer)(long)i);
        XtManageChild(b);
        w_presetb[i] = b;
    }

    f = ed_pg_frame(pg, page, "keysActions");
    r = ed_pg_row(pg, f, "findLabel");
    w_find = XmCreateTextField(r, "find", NULL, 0);
    XtAddCallback(w_find, XmNvalueChangedCallback, find_cb, NULL);
    XtManageChild(w_find);
    k = 0;
    XtSetArg(args[k], XmNselectionPolicy, XmBROWSE_SELECT); k++;
    XtSetArg(args[k], XmNscrollBarDisplayPolicy, XmSTATIC); k++;
    w_list = XmCreateScrolledList(f, "keyList", args, k);
    list_font(w_list);
    XtAddCallback(w_list, XmNbrowseSelectionCallback, list_cb, NULL);
    XtManageChild(w_list);

    f = ed_pg_frame(pg, page, "keysEdit");
    r = ed_pg_row(pg, f, "actionLabel");
    w_action = XmCreateLabel(r, "action", NULL, 0);
    set_label(w_action, " ");
    XtManageChild(w_action);
    for (i = 0; i < ED_BIND_SLOTS; i++)
        build_row(pg, f, i);
    w_note = XmCreateLabel(f, "keysNote", NULL, 0);
    note("");
    XtManageChild(w_note);
}

/* the map in use into the page */
void ed_kp_fill(ed_app *a)
{
    Arg args[1];

    ed_km_copy(&work, &a->keys);
    XtSetArg(args[0], XmNmenuHistory, w_presetb[work.preset]);
    XtSetValues(w_preset, args, 1);
    fill_list();
    show_action();
    note("");
}

/* the page's map into use */
void ed_kp_apply(ed_app *a)
{
    if (work.b == NULL)
        return;
    ed_km_copy(&a->keys, &work);
    ed_menus_keys(a);
}
