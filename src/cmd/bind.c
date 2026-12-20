/*
 * bind.c - the key map (bind.h): combinations, their words, presets.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "cmd/bind.h"

const char *const ed_kp_names[ED_KP_COUNT] = { "etchdown", "blender",
                                               "maya" };

/* as ndof.h numbers them (ED_NB_*) */
const char *const ed_bind_ndof_names[] = {
    "", "menu", "fit", "top", "left", "right", "front", "bottom", "back",
    "rollcw", "rollccw", "iso1", "iso2",
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12",
    "esc", "alt", "shift", "ctrl", "rotate", "panzoom", "dominant",
    "plus", "minus"
};
const int ed_bind_nndof = (int)(sizeof ed_bind_ndof_names /
                                sizeof ed_bind_ndof_names[0]);

/* what the buttons say */
static const char *const ndof_labels[] = {
    "", "Menu", "Fit", "Top", "Left", "Right", "Front", "Bottom", "Back",
    "Roll CW", "Roll CCW", "ISO 1", "ISO 2",
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12",
    "Esc", "Alt", "Shift", "Ctrl", "Rotate", "Pan/Zoom", "Dom",
    "+", "-"
};

static const char *const mouse_actions[ED_MA_COUNT] = {
    "orbitDrag", "panDrag", "zoomDrag", "wheelZoomIn", "wheelZoomOut",
    "contextMenu"
};

static const char *const button_labels[10] = {
    "", "Left Button", "Middle Button", "Right Button", "Wheel Up",
    "Wheel Down", "Wheel Left", "Wheel Right", "Back Button",
    "Forward Button"
};

unsigned long (*ed_bind_keysym_of)(const char *name);
const char *(*ed_bind_keysym_name)(unsigned long ks);

/* ---- the keys listed ------------------------------------------------ */

/* keysyms (X11/keysymdef.h) */
#define KS_F1       0xffbeUL
#define KS_KP_0     0xffb0UL
#define KS_ESCAPE   0xff1bUL
#define KS_RETURN   0xff0dUL
#define KS_BACK     0xff08UL
#define KS_KP_ENTER 0xff8dUL
#define KS_LEFT     0xff51UL
#define KS_DOWN     0xff54UL

typedef struct {
    int           group;
    unsigned long ks;
    const char   *name, *label;     /* NULL: made (letters, digits...) */
} named;

static const named keys[] = {
    { ED_KG_EDIT, 0x20UL, "space", "Space" },
    { ED_KG_EDIT, 0xff09UL, "Tab", "Tab" },
    { ED_KG_EDIT, KS_RETURN, "Return", "Enter" },
    { ED_KG_EDIT, KS_BACK, "BackSpace", "Backspace" },
    { ED_KG_EDIT, KS_ESCAPE, "Escape", "Esc" },
    { ED_KG_EDIT, 0xffffUL, "Delete", "Delete" },
    { ED_KG_EDIT, 0xff63UL, "Insert", "Insert" },
    { ED_KG_EDIT, 0xff50UL, "Home", "Home" },
    { ED_KG_EDIT, 0xff57UL, "End", "End" },
    { ED_KG_EDIT, 0xff55UL, "Prior", "Page Up" },
    { ED_KG_EDIT, 0xff56UL, "Next", "Page Down" },
    { ED_KG_EDIT, 0xff51UL, "Left", "Left" },
    { ED_KG_EDIT, 0xff53UL, "Right", "Right" },
    { ED_KG_EDIT, 0xff52UL, "Up", "Up" },
    { ED_KG_EDIT, 0xff54UL, "Down", "Down" },
    { ED_KG_EDIT, 0xff61UL, "Print", "Print" },
    { ED_KG_EDIT, 0xff13UL, "Pause", "Pause" },
    { ED_KG_PUNCT, 0x60UL, "grave", "`" },
    { ED_KG_PUNCT, 0x2dUL, "minus", "-" },
    { ED_KG_PUNCT, 0x3dUL, "equal", "=" },
    { ED_KG_PUNCT, 0x5bUL, "bracketleft", "[" },
    { ED_KG_PUNCT, 0x5dUL, "bracketright", "]" },
    { ED_KG_PUNCT, 0x5cUL, "backslash", "\\" },
    { ED_KG_PUNCT, 0x3bUL, "semicolon", ";" },
    { ED_KG_PUNCT, 0x27UL, "apostrophe", "'" },
    { ED_KG_PUNCT, 0x2cUL, "comma", "," },
    { ED_KG_PUNCT, 0x2eUL, "period", "." },
    { ED_KG_PUNCT, 0x2fUL, "slash", "/" },
    { ED_KG_KEYPAD, 0xffaeUL, "KP_Decimal", "Keypad ." },
    { ED_KG_KEYPAD, 0xffafUL, "KP_Divide", "Keypad /" },
    { ED_KG_KEYPAD, 0xffaaUL, "KP_Multiply", "Keypad *" },
    { ED_KG_KEYPAD, 0xffadUL, "KP_Subtract", "Keypad -" },
    { ED_KG_KEYPAD, 0xffabUL, "KP_Add", "Keypad +" },
    { ED_KG_KEYPAD, KS_KP_ENTER, "KP_Enter", "Keypad Enter" }
};
#define NNAMED ((int)(sizeof keys / sizeof keys[0]))

/* letters, digits, F1-F12, the named keys, keypad digits, mouse
   buttons 1-9, the 3D mouse's buttons */
#define NLIST (26 + 10 + 12 + NNAMED + 10 + 9 + 33)
static ed_bind_key list[NLIST];
static int nlist;

static void add(int group, int src, unsigned long code)
{
    if (nlist < NLIST) {
        list[nlist].group = group;
        list[nlist].c.src = src;
        list[nlist].c.mods = 0;
        list[nlist].c.code = code;
        nlist++;
    }
}

static void make_list(void)
{
    int i;

    if (nlist > 0)
        return;
    for (i = 0; i < 26; i++)
        add(ED_KG_LETTER, ED_BS_KEY, (unsigned long)('a' + i));
    for (i = 0; i < 10; i++)
        add(ED_KG_DIGIT, ED_BS_KEY, (unsigned long)('0' + i));
    for (i = 0; i < 12; i++)
        add(ED_KG_FKEY, ED_BS_KEY, KS_F1 + (unsigned long)i);
    for (i = 0; i < NNAMED; i++)
        if (keys[i].group != ED_KG_KEYPAD)
            add(keys[i].group, ED_BS_KEY, keys[i].ks);
    for (i = 0; i < 10; i++)
        add(ED_KG_KEYPAD, ED_BS_KEY, KS_KP_0 + (unsigned long)i);
    for (i = 0; i < NNAMED; i++)
        if (keys[i].group == ED_KG_KEYPAD)
            add(keys[i].group, ED_BS_KEY, keys[i].ks);
    for (i = 1; i <= 9; i++)
        add(ED_KG_MOUSE, ED_BS_BUTTON, (unsigned long)i);
    for (i = 1; i < ed_bind_nndof; i++)
        add(ED_KG_NDOF, ED_BS_NDOF, (unsigned long)i);
}

int ed_bind_nkeys(void)
{
    make_list();
    return nlist;
}

const ed_bind_key *ed_bind_key_at(int i)
{
    make_list();
    return i >= 0 && i < nlist ? &list[i] : NULL;
}

/* ---- actions -------------------------------------------------------- */

int ed_bind_nactions(void)
{
    return ed_cmd_count() + ED_MA_COUNT;
}

const char *ed_bind_action_name(int act)
{
    int nc = ed_cmd_count();

    if (act >= 0 && act < nc)
        return ed_cmd_at(act)->name;
    if (act >= nc && act < nc + ED_MA_COUNT)
        return mouse_actions[act - nc];
    return NULL;
}

int ed_bind_action(const char *name)
{
    int i, n = ed_bind_nactions();

    for (i = 0; i < n; i++)
        if (strcmp(ed_bind_action_name(i), name) == 0)
            return i;
    return -1;
}

int ed_bind_mouse_action(int act)
{
    int m = act - ed_cmd_count();

    return m >= 0 && m < ED_MA_COUNT ? m : -1;
}

/* ---- combinations --------------------------------------------------- */

int ed_combo_eq(const ed_combo *a, const ed_combo *b)
{
    if (a->src == ED_BS_NONE || b->src == ED_BS_NONE)
        return a->src == b->src;
    return a->src == b->src && a->mods == b->mods && a->code == b->code;
}

int ed_combo_nmods(int mods)
{
    int n = 0;

    for (; mods != 0; mods >>= 1)
        n += mods & 1;
    return n;
}

static int same(const char *a, const char *b, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        if (b[i] == '\0' ||
            tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return 0;
    return b[n] == '\0';
}

static void cat(char *buf, const char *s, size_t n)
{
    size_t l = strlen(buf);

    if (l < n)
        ed_strlcpy(buf + l, s, n - l);
}

/* s starts with w (lower case), in any case */
static int prefix(const char *s, const char *w)
{
    for (; *w != '\0'; s++, w++)
        if (tolower((unsigned char)*s) != *w)
            return 0;
    return 1;
}

static const char *key_name(unsigned long ks, char *buf, size_t n)
{
    const char *s;
    int i;

    if ((ks >= 'a' && ks <= 'z') || (ks >= '0' && ks <= '9')) {
        ed_snprintf(buf, n, "%c", (int)ks);
        return buf;
    }
    if (ks >= KS_F1 && ks < KS_F1 + 12) {
        ed_snprintf(buf, n, "F%d", (int)(ks - KS_F1) + 1);
        return buf;
    }
    if (ks >= KS_KP_0 && ks < KS_KP_0 + 10) {
        ed_snprintf(buf, n, "KP_%d", (int)(ks - KS_KP_0));
        return buf;
    }
    for (i = 0; i < NNAMED; i++)
        if (keys[i].ks == ks)
            return keys[i].name;
    if (ed_bind_keysym_name != NULL && (s = ed_bind_keysym_name(ks)) != NULL)
        return s;
    ed_snprintf(buf, n, "0x%lx", ks);
    return buf;
}

static int key_of(const char *s, size_t l, unsigned long *ks)
{
    char buf[64];
    int i;

    if (l == 0 || l >= sizeof buf)
        return 0;
    if (l == 1 && isalnum((unsigned char)s[0])) {
        *ks = (unsigned long)tolower((unsigned char)s[0]);
        return 1;
    }
    if ((s[0] == 'F' || s[0] == 'f') && l <= 3 &&
        isdigit((unsigned char)s[1])) {
        i = atoi(s + 1);
        if (i >= 1 && i <= 12 && (l == 2 || isdigit((unsigned char)s[2]))) {
            *ks = KS_F1 + (unsigned long)(i - 1);
            return 1;
        }
    }
    if (l == 4 && prefix(s, "kp_") && isdigit((unsigned char)s[3])) {
        *ks = KS_KP_0 + (unsigned long)(s[3] - '0');
        return 1;
    }
    for (i = 0; i < NNAMED; i++)
        if (same(s, keys[i].name, l)) {
            *ks = keys[i].ks;
            return 1;
        }
    if (ed_bind_keysym_of != NULL) {
        memcpy(buf, s, l);
        buf[l] = '\0';
        *ks = ed_bind_keysym_of(buf);
        return *ks != 0;
    }
    return 0;
}

int ed_combo_parse(const char *s, ed_combo *c)
{
    const char *p, *e;
    size_t l;
    int i;

    c->src = ED_BS_NONE;
    c->mods = 0;
    c->code = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    l = strlen(s);
    while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t'))
        l--;
    if (l == 0 || same(s, "none", l))
        return 1;
    for (p = s; ; p = e + 1) {
        while (*p == ' ')
            p++;
        for (e = p; e < s + l && *e != '+'; e++)
            ;
        i = (int)(e - p);
        while (i > 0 && p[i - 1] == ' ')
            i--;
        if (e < s + l) {                        /* a modifier */
            if (same(p, "shift", (size_t)i))
                c->mods |= ED_KM_SHIFT;
            else if (same(p, "ctrl", (size_t)i) ||
                     same(p, "control", (size_t)i))
                c->mods |= ED_KM_CTRL;
            else if (same(p, "alt", (size_t)i) || same(p, "mod1", (size_t)i)
                     || same(p, "meta", (size_t)i))
                c->mods |= ED_KM_ALT;
            else if (same(p, "super", (size_t)i) ||
                     same(p, "mod4", (size_t)i))
                c->mods |= ED_KM_SUPER;
            else
                return 0;
            continue;
        }
        /* the key */
        if (i == 7 && prefix(p, "button") && p[6] >= '1' && p[6] <= '9') {
            c->src = ED_BS_BUTTON;
            c->code = (unsigned long)(p[6] - '0');
            return 1;
        }
        if (i > 5 && prefix(p, "ndof:")) {
            int k;

            for (k = 1; k < ed_bind_nndof; k++)
                if (same(p + 5, ed_bind_ndof_names[k], (size_t)i - 5)) {
                    c->src = ED_BS_NDOF;
                    c->code = (unsigned long)k;
                    return 1;
                }
            c->mods = 0;
            return 0;
        }
        if (!key_of(p, (size_t)i, &c->code)) {
            c->mods = 0;
            return 0;
        }
        c->src = ED_BS_KEY;
        return 1;
    }
}

static void mods_text(int mods, char *buf, size_t n)
{
    buf[0] = '\0';
    if (mods & ED_KM_CTRL)
        cat(buf, "Ctrl+", n);
    if (mods & ED_KM_ALT)
        cat(buf, "Alt+", n);
    if (mods & ED_KM_SHIFT)
        cat(buf, "Shift+", n);
    if (mods & ED_KM_SUPER)
        cat(buf, "Super+", n);
}

void ed_combo_format(const ed_combo *c, char *buf, size_t n)
{
    char m[40], k[40];

    if (c->src == ED_BS_NONE) {
        ed_snprintf(buf, n, "none");
        return;
    }
    mods_text(c->mods, m, sizeof m);
    if (c->src == ED_BS_BUTTON)
        ed_snprintf(buf, n, "%sButton%lu", m, c->code);
    else if (c->src == ED_BS_NDOF)
        ed_snprintf(buf, n, "%sNdof:%s", m, (int)c->code < ed_bind_nndof
                    ? ed_bind_ndof_names[c->code] : "?");
    else
        ed_snprintf(buf, n, "%s%s", m, key_name(c->code, k, sizeof k));
}

void ed_combo_label(const ed_combo *c, char *buf, size_t n)
{
    char m[40], k[40];
    const char *t = NULL;
    int i;

    buf[0] = '\0';
    if (c->src == ED_BS_NONE)
        return;
    mods_text(c->mods, m, sizeof m);
    if (c->src == ED_BS_BUTTON) {
        if (c->code >= 1 && c->code <= 9)
            t = button_labels[c->code];
        else {
            ed_snprintf(k, sizeof k, "Button %lu", c->code);
            t = k;
        }
    } else if (c->src == ED_BS_NDOF) {
        ed_snprintf(k, sizeof k, "3D Mouse %s", (int)c->code < ed_bind_nndof
                    ? ndof_labels[c->code] : "?");
        t = k;
    } else if (c->code >= 'a' && c->code <= 'z') {
        ed_snprintf(k, sizeof k, "%c", (int)toupper((int)c->code));
        t = k;
    } else if (c->code >= KS_KP_0 && c->code < KS_KP_0 + 10) {
        ed_snprintf(k, sizeof k, "Keypad %d", (int)(c->code - KS_KP_0));
        t = k;
    } else {
        for (i = 0; i < NNAMED && t == NULL; i++)
            if (keys[i].ks == c->code)
                t = keys[i].label;
        if (t == NULL)
            t = key_name(c->code, k, sizeof k);
    }
    ed_snprintf(buf, n, "%s%s", m, t);
}

int ed_combo_refused(const ed_combo *c, int act)
{
    int ma = ed_bind_mouse_action(act);
    unsigned long k = c->code;

    if (c->src == ED_BS_NONE)
        return ED_CR_OK;
    if (ed_combo_nmods(c->mods) > 2)
        return ED_CR_MODS;
    if (ma >= 0) {
        if (c->src != ED_BS_BUTTON)
            return ED_CR_MOUSE;
        if (ma <= ED_MA_ZOOM && k >= 4 && k <= 7)
            return ED_CR_MOUSE;             /* a wheel does not drag */
    }
    if (c->src == ED_BS_BUTTON && k == 1 &&
        !(c->mods & (ED_KM_ALT | ED_KM_SUPER)))
        return ED_CR_TOOL;                  /* the tools' button */
    if (c->src != ED_BS_KEY || (c->mods & ~ED_KM_SHIFT) != 0)
        return ED_CR_OK;
    /* the Measurements box's: 10,20,30  3'6"  -1.5  1/2  *5  [1,2,3] */
    if ((k >= '0' && k <= '9') || k == '.' || k == ',' || k == '-' ||
        k == '/' || k == '\'' || k == '[')
        return ED_CR_TYPING;
    if (k == KS_RETURN || k == KS_KP_ENTER || k == KS_BACK ||
        k == KS_ESCAPE || (k >= KS_LEFT && k <= KS_DOWN))
        return ED_CR_FIXED;
    return ED_CR_OK;
}

/* ---- presets -------------------------------------------------------- */

typedef struct {
    const char *act, *a, *b;
} pre;

/* every preset: the 3D mouse's buttons as Blender has them, the wheel,
   the context menu */
static const pre common[] = {
    { "preferences", "Ndof:menu", NULL },
    { "escape", "Ndof:esc", NULL },
    { "ndofRotate", "Ndof:rotate", NULL },
    { "ndofPanZoom", "Ndof:panzoom", NULL },
    { "ndofDominant", "Ndof:dominant", NULL },
    { "ndofFaster", "Ndof:plus", NULL },
    { "ndofSlower", "Ndof:minus", NULL },
    { "wheelZoomIn", "Button4", NULL },
    { "wheelZoomOut", "Button5", NULL },
    { "contextMenu", "Button3", NULL },
    { NULL, NULL, NULL }
};

/* SketchUp's keys */
static const pre p_etchdown[] = {
    { "new", "Ctrl+n", NULL }, { "open", "Ctrl+o", NULL },
    { "save", "Ctrl+s", NULL }, { "saveAs", "Ctrl+Shift+s", NULL },
    { "quit", "Ctrl+q", NULL },
    { "undo", "Ctrl+z", NULL }, { "redo", "Ctrl+y", NULL },
    { "cut", "Ctrl+x", NULL }, { "copy", "Ctrl+c", NULL },
    { "paste", "Ctrl+v", NULL }, { "erase", "Delete", NULL },
    { "selectAll", "Ctrl+a", NULL }, { "selectNone", "Ctrl+t", NULL },
    { "makeGroup", "Ctrl+g", NULL }, { "makeComponent", "g", NULL },
    { "backEdges", "k", NULL },
    { "iso", "Ctrl+1", "Ndof:iso1" }, { "top", "Ctrl+2", "Ndof:top" },
    { "front", "Ctrl+3", "Ndof:front" }, { "right", "Ctrl+4", "Ndof:right" },
    { "back", "Ctrl+5", "Ndof:back" }, { "left", "Ctrl+6", "Ndof:left" },
    { "bottom", "Ctrl+7", "Ndof:bottom" },
    { "zoomWindow", "Ctrl+Shift+w", NULL },
    { "zoomExtents", "Shift+z", "Ndof:fit" },
    { "zoomIn", "Prior", NULL }, { "zoomOut", "Next", NULL },
    { "line", "l", NULL }, { "rectangle", "r", NULL },
    { "circle", "c", NULL }, { "arc", "a", NULL },
    { "select", "space", NULL }, { "eraser", "e", NULL },
    { "paintBucket", "b", NULL }, { "pushpull", "p", NULL },
    { "move", "m", NULL }, { "rotate", "q", NULL },
    { "offset", "f", NULL }, { "scale", "s", NULL },
    { "tape", "t", NULL }, { "orbit", "o", NULL },
    { "pan", "h", NULL }, { "zoom", "z", NULL },
    { "dump", "Ctrl+Shift+d", NULL },
    { "orbitDrag", "Button2", "Alt+Button1" },
    { "panDrag", "Shift+Button2", "Alt+Shift+Button1" },
    { "zoomDrag", "Ctrl+Button2", "Ctrl+Alt+Button1" },
    { NULL, NULL, NULL }
};

/* Blender 2.8 and later, for what EtchDown has; EtchDown's tool keys
   where Blender's do not want the letter */
static const pre p_blender[] = {
    { "new", "Ctrl+n", NULL }, { "open", "Ctrl+o", NULL },
    { "save", "Ctrl+s", NULL }, { "saveAs", "Ctrl+Shift+s", NULL },
    { "quit", "Ctrl+q", NULL },
    { "undo", "Ctrl+z", NULL }, { "redo", "Ctrl+Shift+z", NULL },
    { "cut", "Ctrl+x", NULL }, { "copy", "Ctrl+c", NULL },
    { "paste", "Ctrl+v", NULL }, { "pasteInPlace", "Ctrl+Shift+v", NULL },
    { "erase", "x", "Delete" },
    { "selectAll", "a", NULL }, { "selectNone", "Alt+a", NULL },
    { "makeGroup", "Ctrl+g", NULL },
    { "hide", "h", NULL }, { "unhideAll", "Alt+h", NULL },
    { "editGroup", "Tab", NULL }, { "closeGroup", "Ctrl+Tab", NULL },
    { "xray", "Alt+z", NULL }, { "wireframe", "Shift+z", NULL },
    { "iso", "Ndof:iso1", NULL },
    { "front", "KP_1", "Ndof:front" }, { "back", "Ctrl+KP_1", "Ndof:back" },
    { "right", "KP_3", "Ndof:right" }, { "left", "Ctrl+KP_3", "Ndof:left" },
    { "top", "KP_7", "Ndof:top" }, { "bottom", "Ctrl+KP_7", "Ndof:bottom" },
    { "toggleProjection", "KP_5", NULL },
    { "zoomExtents", "Home", "Ndof:fit" },
    { "zoomIn", "KP_Add", NULL }, { "zoomOut", "KP_Subtract", NULL },
    { "zoomWindow", "Shift+b", NULL },
    { "select", "w", "space" }, { "move", "g", NULL },
    { "rotate", "r", NULL }, { "scale", "s", NULL },
    { "pushpull", "e", NULL },
    { "line", "l", NULL }, { "circle", "c", NULL },
    { "tape", "t", NULL }, { "paintBucket", "b", NULL },
    { "offset", "f", NULL }, { "orbit", "o", NULL },
    { "zoom", "z", NULL },
    { "orbitDrag", "Button2", "Alt+Button1" },
    { "panDrag", "Shift+Button2", "Alt+Shift+Button1" },
    { "zoomDrag", "Ctrl+Button2", "Ctrl+Alt+Button1" },
    { NULL, NULL, NULL }
};

/* Maya's */
static const pre p_maya[] = {
    { "new", "Ctrl+n", NULL }, { "open", "Ctrl+o", NULL },
    { "save", "Ctrl+s", NULL }, { "saveAs", "Ctrl+Shift+s", NULL },
    { "quit", "Ctrl+q", NULL },
    { "undo", "Ctrl+z", "z" }, { "redo", "Ctrl+y", "Shift+z" },
    { "cut", "Ctrl+x", NULL }, { "copy", "Ctrl+c", NULL },
    { "paste", "Ctrl+v", NULL }, { "erase", "Delete", NULL },
    { "selectAll", "Ctrl+a", NULL }, { "selectNone", "Ctrl+t", NULL },
    { "makeGroup", "Ctrl+g", NULL },
    { "hide", "Ctrl+h", NULL }, { "unhideAll", "Shift+h", NULL },
    { "iso", "Ctrl+1", "Ndof:iso1" }, { "top", "Ctrl+2", "Ndof:top" },
    { "front", "Ctrl+3", "Ndof:front" }, { "right", "Ctrl+4", "Ndof:right" },
    { "back", "Ctrl+5", "Ndof:back" }, { "left", "Ctrl+6", "Ndof:left" },
    { "bottom", "Ctrl+7", "Ndof:bottom" },
    { "zoomExtents", "a", "Ndof:fit" },
    { "zoomIn", "Prior", NULL }, { "zoomOut", "Next", NULL },
    { "select", "q", "space" }, { "move", "w", NULL },
    { "rotate", "e", NULL }, { "scale", "r", NULL },
    { "line", "l", NULL }, { "circle", "c", NULL },
    { "tape", "t", NULL }, { "paintBucket", "b", NULL },
    { "pushpull", "p", NULL },
    { "orbitDrag", "Alt+Button1", NULL },
    { "panDrag", "Alt+Button2", NULL },
    { "zoomDrag", "Alt+Button3", "Ctrl+Alt+Button1" },
    { NULL, NULL, NULL }
};

static const pre *const presets[ED_KP_COUNT] = {
    p_etchdown, p_blender, p_maya
};

/* ---- key maps ------------------------------------------------------- */

static void clear(ed_combo *c)
{
    c->src = ED_BS_NONE;
    c->mods = 0;
    c->code = 0;
}

int ed_km_init(ed_keymap *k)
{
    int i;

    k->n = ed_bind_nactions();
    k->preset = ED_KP_ETCHDOWN;
    k->b = (ed_combo *)ed_malloc(sizeof(ed_combo) * (size_t)k->n *
                                 ED_BIND_SLOTS);
    for (i = 0; i < k->n * ED_BIND_SLOTS; i++)
        clear(&k->b[i]);
    return 1;
}

void ed_km_free(ed_keymap *k)
{
    ed_free(k->b);
    k->b = NULL;
    k->n = 0;
}

int ed_km_copy(ed_keymap *dst, const ed_keymap *src)
{
    if (dst->b == NULL || dst->n != src->n) {
        ed_km_free(dst);
        dst->b = (ed_combo *)ed_malloc(sizeof(ed_combo) * (size_t)src->n *
                                       ED_BIND_SLOTS);
        dst->n = src->n;
    }
    memcpy(dst->b, src->b, sizeof(ed_combo) * (size_t)src->n *
           ED_BIND_SLOTS);
    dst->preset = src->preset;
    return 1;
}

static void fill(ed_keymap *k, const pre *p)
{
    int act;

    for (; p->act != NULL; p++) {
        act = ed_bind_action(p->act);
        if (act < 0 || act >= k->n)
            continue;
        ed_combo_parse(p->a, &ED_KM_AT(k, act, 0));
        if (p->b != NULL)
            ed_combo_parse(p->b, &ED_KM_AT(k, act, 1));
    }
}

void ed_km_preset(ed_keymap *k, int preset)
{
    int i;

    if (preset < 0 || preset >= ED_KP_COUNT)
        preset = ED_KP_ETCHDOWN;
    for (i = 0; i < k->n * ED_BIND_SLOTS; i++)
        clear(&k->b[i]);
    k->preset = preset;
    fill(k, presets[preset]);
    fill(k, common);
}

int ed_km_find(const ed_keymap *k, const ed_combo *c, int *slot)
{
    int i, s;

    if (c->src == ED_BS_NONE)
        return -1;
    for (i = 0; i < k->n; i++)
        for (s = 0; s < ED_BIND_SLOTS; s++)
            if (ed_combo_eq(&ED_KM_AT(k, i, s), c)) {
                if (slot != NULL)
                    *slot = s;
                return i;
            }
    return -1;
}

int ed_km_set_text(ed_keymap *k, int act, const char *text)
{
    char part[80];
    const char *p = text, *e;
    ed_combo c;
    int s, ok = 1;
    size_t l;

    if (act < 0 || act >= k->n)
        return 0;
    for (s = 0; s < ED_BIND_SLOTS; s++)
        clear(&ED_KM_AT(k, act, s));
    for (s = 0; s < ED_BIND_SLOTS && *p != '\0'; s++) {
        for (e = p; *e != '\0' && *e != ','; e++)
            ;
        l = (size_t)(e - p);
        if (l >= sizeof part)
            l = sizeof part - 1;
        memcpy(part, p, l);
        part[l] = '\0';
        if (ed_combo_parse(part, &c) &&
            ed_combo_refused(&c, act) == ED_CR_OK)
            ED_KM_AT(k, act, s) = c;
        else
            ok = 0;
        p = *e == ',' ? e + 1 : e;
    }
    return ok;
}

void ed_km_text(const ed_keymap *k, int act, char *buf, size_t n)
{
    char one[80];
    int s, last;

    buf[0] = '\0';
    for (last = ED_BIND_SLOTS - 1; last > 0 &&
         ED_KM_AT(k, act, last).src == ED_BS_NONE; last--)
        ;
    for (s = 0; s <= last; s++) {
        ed_combo_format(&ED_KM_AT(k, act, s), one, sizeof one);
        if (s > 0)
            cat(buf, ", ", n);
        cat(buf, one, n);
    }
}

int ed_km_is_preset(const ed_keymap *k, int act)
{
    static ed_keymap cache[ED_KP_COUNT];
    ed_keymap *p;
    int s;

    if (k->preset < 0 || k->preset >= ED_KP_COUNT)
        return 0;
    p = &cache[k->preset];
    if (p->n != k->n) {
        ed_km_free(p);
        if (!ed_km_init(p))
            return 0;
        ed_km_preset(p, k->preset);
    }
    for (s = 0; s < ED_BIND_SLOTS; s++)
        if (!ed_combo_eq(&ED_KM_AT(k, act, s), &ED_KM_AT(p, act, s)))
            return 0;
    return 1;
}

int ed_km_put(ed_keymap *k, int act, int slot, const ed_combo *c)
{
    int other, os = 0;

    if (c->src != ED_BS_NONE) {
        other = ed_km_find(k, c, &os);
        if (other >= 0 && !(other == act && os == slot))
            clear(&ED_KM_AT(k, other, os));
    } else {
        other = -1;
    }
    ED_KM_AT(k, act, slot) = *c;
    return other == act ? -1 : other;
}
