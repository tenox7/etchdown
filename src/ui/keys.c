/*
 * keys.c - the key map at work (cmd/bind.h): from the settings and
 * resources, into the menus' shortcut texts, and from X events to
 * actions.  Every key that reaches a widget of the main window comes
 * here first; a bound combination runs its action and goes no further.
 * The Measurements box keeps the plain keys while the user types a
 * value into it (Ctrl and Alt combinations still run).  The viewport
 * asks about mouse buttons (ed_keys_button), the 3D mouse about its
 * buttons (ed_keys_ndof).
 *
 * Settings (resources, so ~/.etchdown/settings, app-defaults and -xrm
 * all work):
 *   EtchDown.keyPreset: etchdown | blender | maya
 *   EtchDown.key.<action>: Ctrl+Shift+s, F12      (or none)
 */
#include <stdio.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xresource.h>
#include <X11/Xatom.h>
#include <Xm/Xm.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "cmd/bind.h"
#include "ui/app.h"

static unsigned long ks_of(const char *name)
{
    KeySym ks = XStringToKeysym((char *)name);

    return ks == NoSymbol ? 0 : (unsigned long)ks;
}

static const char *ks_name(unsigned long ks)
{
    return XKeysymToString((KeySym)ks);
}

/* The application's resource `name` ("key.undo"), of class
   EtchDown.<cls>, or NULL.  The program's own name is one component,
   whatever is in it: a file called etchdown-irix-6.5 has dots in its
   name, and a name string made with it had too many components. */
const char *ed_keys_resource(ed_app *a, const char *name, const char *cls)
{
    XrmQuark nq[10], cq[10];
    XrmRepresentation rep;
    XrmValue v;

    nq[0] = XrmStringToQuark(XtName(a->top));
    cq[0] = XrmStringToQuark("EtchDown");
    XrmStringToQuarkList((char *)name, nq + 1);
    XrmStringToQuarkList((char *)cls, cq + 1);
    if (XrmQGetResource(XtDatabase(a->dpy), nq, cq, &rep, &v) &&
        v.addr != NULL)
        return (const char *)v.addr;
    return NULL;
}

static const char *resource(ed_app *a, const char *name, const char *cls)
{
    return ed_keys_resource(a, name, cls);
}

/* The modifier bits of Alt and Super, from the server's own map: a PC
   has them on Mod1 and Mod4, a Sun keyboard has Alt on Mod4 and Meta
   (its diamond key) on Mod1, and some servers have Num Lock on Mod4,
   which must not count.  With no Alt key, Meta is Alt (HP's Extend
   char); a Meta key next to an Alt key is Super. */
static unsigned int alt_mask = Mod1Mask, super_mask;

static void find_mods(Display *dpy)
{
    XModifierKeymap *m = XGetModifierMapping(dpy);
    unsigned int alt = 0, meta = 0, sup = 0;
    int lo = 0, hi = 0, per = 0, i, j, k;
    KeySym *map, ks;
    KeyCode kc;

    if (m == NULL)
        return;
    XDisplayKeycodes(dpy, &lo, &hi);
    map = XGetKeyboardMapping(dpy, (KeyCode)lo, hi - lo + 1, &per);
    for (i = Mod1MapIndex; map != NULL && i <= Mod5MapIndex; i++)
        for (j = 0; j < m->max_keypermod; j++) {
            kc = m->modifiermap[i * m->max_keypermod + j];
            if (kc < lo || kc > hi)
                continue;               /* 0: no key */
            for (k = 0; k < 2 && k < per; k++) {
                ks = map[(kc - lo) * per + k];
                if (ks == XK_Alt_L || ks == XK_Alt_R)
                    alt |= 1U << i;
                else if (ks == XK_Meta_L || ks == XK_Meta_R)
                    meta |= 1U << i;
                else if (ks == XK_Super_L || ks == XK_Super_R)
                    sup |= 1U << i;
            }
        }
    if (map != NULL)
        XFree((char *)map);
    XFreeModifiermap(m);
    alt_mask = alt != 0 ? alt : meta != 0 ? meta : Mod1Mask;
    super_mask = (sup & ~alt_mask) != 0 ? sup & ~alt_mask
                                        : meta & ~alt_mask;
}

unsigned int ed_keys_alt(void)
{
    return alt_mask;
}

/* a key's or a button's word: EtchDown.keyName.<name> */
static ed_app *word_app;

static const char *word(const char *name)
{
    char n[96];

    if (word_app == NULL)
        return NULL;
    ed_snprintf(n, sizeof n, "keyName.%s", name);
    return resource(word_app, n, "KeyName.Key");
}

void ed_keys_init(ed_app *a)
{
    char name[96];
    const char *s;
    int i, p = ED_KP_ETCHDOWN;

    ed_bind_keysym_of = ks_of;
    ed_bind_keysym_name = ks_name;
    word_app = a;
    ed_bind_word = word;
    find_mods(a->dpy);
    if (a->verbose)
        fprintf(stderr, "etchdown: modifiers: Alt 0x%x, Super 0x%x\n",
                alt_mask, super_mask);
    if (!ed_km_init(&a->keys))
        return;
    s = resource(a, "keyPreset", "KeyPreset");
    for (i = 0; s != NULL && i < ED_KP_COUNT; i++)
        if (ed_strcasecmp(s, ed_kp_names[i]) == 0)
            p = i;
    ed_km_preset(&a->keys, p);
    for (i = 0; i < a->keys.n; i++) {
        ed_snprintf(name, sizeof name, "key.%s", ed_bind_action_name(i));
        s = resource(a, name, "Key.Action");
        if (s != NULL && !ed_km_set_text(&a->keys, i, s))
            ed_warn("%s: \"%s\" is not a key here", name, s);
    }
}

/* the settings file's lines: the preset, and what differs from it */
void ed_keys_save(const ed_keymap *k, ed_sbuf *b)
{
    char text[200];
    int i;

    ed_sb_printf(b, "EtchDown.keyPreset: %s\n", ed_kp_names[k->preset]);
    for (i = 0; i < k->n; i++)
        if (!ed_km_is_preset(k, i)) {
            ed_km_text(k, i, text, sizeof text);
            ed_sb_printf(b, "EtchDown.key.%s: %s\n",
                         ed_bind_action_name(i), text);
        }
}

/* what a person calls it: "File > Save As", "Orbit (drag)" */
void ed_keys_action_label(ed_app *a, int act, char *buf, size_t n)
{
    char name[96];
    const char *s, *an = ed_bind_action_name(act);
    const ed_cmd *c;

    if (an == NULL) {
        ed_snprintf(buf, n, "?");
        return;
    }
    c = act < ed_cmd_count() ? ed_cmd_at(act) : NULL;
    if (c != NULL && ed_menu_path(c, buf, n))
        return;
    ed_snprintf(name, sizeof name, "actionLabel.%s", an);
    s = resource(a, name, "ActionLabel.Action");
    ed_snprintf(buf, n, "%s", s != NULL ? s : an);
}

int ed_keys_mods(unsigned int state)
{
    return ((state & ShiftMask) ? ED_KM_SHIFT : 0) |
           ((state & ControlMask) ? ED_KM_CTRL : 0) |
           ((state & alt_mask) ? ED_KM_ALT : 0) |
           ((state & super_mask) ? ED_KM_SUPER : 0);
}

/* A key press as a combination; src ED_BS_NONE for a modifier alone.
   The key is the one without Shift (Shift is a modifier), and the
   keypad's digits are digits whatever Num Lock says. */
void ed_keys_of_event(XKeyEvent *ke, ed_combo *c)
{
    KeySym ks = XLookupKeysym(ke, 0), ks1;

    c->src = ED_BS_NONE;
    c->mods = ed_keys_mods(ke->state);
    c->code = 0;
    if (ks == NoSymbol || IsModifierKey(ks))
        return;
    if (IsKeypadKey(ks)) {      /* X11R6's KP_Home ... KP_Delete too */
        ks1 = XLookupKeysym(ke, 1);
        if ((ks1 >= XK_KP_0 && ks1 <= XK_KP_9) || ks1 == XK_KP_Decimal)
            ks = ks1;
    }
    if (ks >= XK_A && ks <= XK_Z)
        ks += XK_a - XK_A;
    c->src = ED_BS_KEY;
    c->code = (unsigned long)ks;
}

int ed_keys_find(ed_app *a, const ed_combo *c)
{
    return a->keys.b != NULL ? ed_km_find(&a->keys, c, NULL) : -1;
}

/* A command runs; mouse actions only from the viewport. */
int ed_keys_run(ed_app *a, int act)
{
    if (act < 0 || act >= ed_cmd_count())
        return 0;
    if (ed_cmd_run(ed_cmd_at(act)))
        ed_menus_refresh(a);
    return 1;
}

/* ---- the keyboard --------------------------------------------------- */

static void key_ev(Widget w, XtPointer client, XEvent *ev, Boolean *cont)
{
    ed_app *a = (ed_app *)client;
    ed_combo c;
    int act;

    ED_UNUSED(w);
    if (ev->type != KeyPress || ed_menu_posted())
        return;
    ed_keys_of_event(&ev->xkey, &c);
    if (c.src == ED_BS_NONE)
        return;
    /* a value being typed keeps its keys */
    if (a->vcb_user && (c.mods & ~ED_KM_SHIFT) == 0)
        return;
    act = ed_keys_find(a, &c);
    if (act < 0 || ed_bind_mouse_action(act) >= 0)
        return;
    *cont = False;
    ed_keys_run(a, act);
}

static void install(ed_app *a, Widget w)
{
    WidgetList ch = NULL;
    Cardinal n = 0, i;

    if (!XtIsWidget(w))
        return;                         /* gadgets have no events */
    XtInsertEventHandler(w, KeyPressMask, False, key_ev, (XtPointer)a,
                         XtListHead);
    if (!XtIsComposite(w))
        return;
    XtVaGetValues(w, XmNchildren, &ch, XmNnumChildren, &n, NULL);
    for (i = 0; i < n; i++)
        install(a, ch[i]);
}

/* every widget of the main window, as Motif does for accelerators */
void ed_keys_install(ed_app *a)
{
    install(a, a->mainw);
}

/* ---- the 3D mouse --------------------------------------------------- */

/* nb pressed: returns 1 if a binding took it */
int ed_keys_ndof(ed_app *a, int nb)
{
    Window root, child;
    int rx, ry, wx, wy, act;
    unsigned int mask = 0;
    ed_combo c;

    c.src = ED_BS_NDOF;
    c.code = (unsigned long)nb;
    c.mods = 0;
    if (XQueryPointer(a->dpy, XtWindow(a->top), &root, &child, &rx, &ry,
                      &wx, &wy, &mask))
        c.mods = ed_keys_mods(mask);
    act = ed_keys_find(a, &c);
    if (act < 0 && c.mods != 0) {
        c.mods = 0;                     /* the button alone */
        act = ed_keys_find(a, &c);
    }
    if (act < 0)
        return 0;
    ed_keys_run(a, act);
    return 1;
}

/* Capture (keyspage.c) takes the next 3D mouse button */
static int capturing, captured;

void ed_keys_capture(int on)
{
    capturing = on;
    captured = 0;
}

int ed_keys_captured(void)
{
    return captured;
}

/* m3d.c: a button pressed; 1 if Capture took it */
int ed_keys_capture_take(ed_app *a, int nb)
{
    XEvent ev;

    if (!capturing || captured != 0)
        return 0;
    captured = nb;
    /* Capture waits in XtAppNextEvent, which spacenavd's socket does not
       wake: an event of our own does */
    memset(&ev, 0, sizeof ev);
    ev.xclient.type = ClientMessage;
    ev.xclient.window = XtWindow(a->top);
    ev.xclient.message_type = XA_INTEGER;
    ev.xclient.format = 32;
    XSendEvent(a->dpy, XtWindow(a->top), False, NoEventMask, &ev);
    XFlush(a->dpy);
    return 1;
}

/* a text of the Keys page: EtchDown.keysText.<name>, else def */
const char *ed_keys_text(ed_app *a, const char *name, const char *def)
{
    char n[96];
    const char *s;

    ed_snprintf(n, sizeof n, "keysText.%s", name);
    s = resource(a, n, "KeysText.Text");
    return s != NULL ? s : def;
}

/* ---- the mouse ------------------------------------------------------ */

int ed_keys_button(ed_app *a, unsigned int button, unsigned int state)
{
    ed_combo c;

    c.src = ED_BS_BUTTON;
    c.code = button;
    c.mods = ed_keys_mods(state);
    return ed_keys_find(a, &c);
}
