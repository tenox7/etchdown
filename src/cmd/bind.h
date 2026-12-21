/*
 * bind.h - what keys, mouse buttons and 3D mouse buttons do: a key map
 * from every action (the commands of cmd.h, then the viewport's mouse
 * actions) to two combinations each, a primary one (shown in the menus)
 * and an alternate.  A combination is up to two modifiers and a key or
 * button.  Presets: EtchDown's own (SketchUp's keys), Blender's and
 * Maya's.  No X here: keys are X keysyms by number.
 */
#ifndef ED_BIND_H
#define ED_BIND_H

#include <stddef.h>

#define ED_BIND_SLOTS 2         /* primary, alternate */

/* where a combination's key is */
enum { ED_BS_NONE, ED_BS_KEY, ED_BS_BUTTON, ED_BS_NDOF };

/* modifiers; at most two in a combination */
#define ED_KM_SHIFT 1
#define ED_KM_CTRL  2
#define ED_KM_ALT   4
#define ED_KM_SUPER 8
#define ED_KM_ALL   15

typedef struct {
    int           src;          /* ED_BS_* */
    int           mods;         /* ED_KM_* */
    unsigned long code;         /* keysym; button 1-9 (4, 5 the wheel);
                                   3D mouse button (ndof.h ED_NB_*) */
} ed_combo;

/* the viewport's mouse actions, after the commands */
enum { ED_MA_ORBIT, ED_MA_PAN, ED_MA_ZOOM, ED_MA_WHEEL_IN, ED_MA_WHEEL_OUT,
       ED_MA_CONTEXT, ED_MA_COUNT };

/* presets */
enum { ED_KP_ETCHDOWN, ED_KP_BLENDER, ED_KP_MAYA, ED_KP_COUNT };
extern const char *const ed_kp_names[ED_KP_COUNT];   /* "etchdown" ... */

/* why a combination cannot be bound (ed_combo_refused) */
enum { ED_CR_OK, ED_CR_TYPING, ED_CR_FIXED, ED_CR_TOOL, ED_CR_MOUSE,
       ED_CR_MODS };

/* 3D mouse buttons by Blender's names, by ED_NB_* (ndof.h): "" for
   none, then "menu", "fit", ... */
extern const char *const ed_bind_ndof_names[];
extern const int ed_bind_nndof;

/* Keys the Keys page lists, in groups. */
enum { ED_KG_LETTER, ED_KG_DIGIT, ED_KG_FKEY, ED_KG_EDIT, ED_KG_PUNCT,
       ED_KG_KEYPAD, ED_KG_MOUSE, ED_KG_NDOF, ED_KG_COUNT };
typedef struct {
    int           group;        /* ED_KG_* */
    ed_combo      c;            /* src and code; no modifiers */
} ed_bind_key;
int  ed_bind_nkeys(void);
const ed_bind_key *ed_bind_key_at(int i);

/* Key names other than the ones listed, both ways (the UI sets these to
   XStringToKeysym and XKeysymToString); NULL: only the listed ones. */
extern unsigned long (*ed_bind_keysym_of)(const char *name);
extern const char *(*ed_bind_keysym_name)(unsigned long ks);
/* The caller's word for a key or button, by its name ("Prior",
   "Button1", "Ndof_fit"; "Ndof" and "KP": the words before a 3D mouse
   button and a keypad digit); NULL: none.  NULL: the names are shown. */
extern const char *(*ed_bind_word)(const char *name);

/* The actions: ed_cmd_count() commands, then ED_MA_COUNT. */
int         ed_bind_nactions(void);
const char *ed_bind_action_name(int act);
int         ed_bind_action(const char *name);           /* -1: none */
int         ed_bind_mouse_action(int act);              /* ED_MA_*, -1 */

int  ed_combo_eq(const ed_combo *a, const ed_combo *b);
int  ed_combo_nmods(int mods);
/* "Ctrl+Shift+s", "Alt+Button1", "Ndof:fit", "F12", "KP_7", "none";
   case and spaces around + do not matter.  Returns 1 if understood. */
int  ed_combo_parse(const char *s, ed_combo *c);
/* the same words, the way parse reads them */
void ed_combo_format(const ed_combo *c, char *buf, size_t n);
/* for people: "Ctrl+Shift+S", "Alt+Left Button", "3D Mouse Fit",
   "Keypad 7", "Page Up"; "" for none */
void ed_combo_label(const ed_combo *c, char *buf, size_t n);
/* ED_CR_*: whether act may have c */
int  ed_combo_refused(const ed_combo *c, int act);

/* ---- key maps ------------------------------------------------------ */

typedef struct {
    int       n;                /* actions */
    ed_combo *b;                /* n * ED_BIND_SLOTS */
    int       preset;           /* ED_KP_* it started from */
} ed_keymap;

#define ED_KM_AT(k, act, slot) ((k)->b[(act) * ED_BIND_SLOTS + (slot)])

/* for the actions there are now (after ed_cmd_register) */
int  ed_km_init(ed_keymap *k);
void ed_km_free(ed_keymap *k);
int  ed_km_copy(ed_keymap *dst, const ed_keymap *src);
void ed_km_preset(ed_keymap *k, int preset);
int  ed_km_find(const ed_keymap *k, const ed_combo *c, int *slot);
/* "Ctrl+s, F12" or "none" (or "" for none) into act's slots; 0 if a
   part is not understood (the others are kept) */
int  ed_km_set_text(ed_keymap *k, int act, const char *text);
void ed_km_text(const ed_keymap *k, int act, char *buf, size_t n);
/* act binds the same as in its preset */
int  ed_km_is_preset(const ed_keymap *k, int act);
/* Puts c into act's slot; another action holding it loses it.
   Returns that action, or -1. */
int  ed_km_put(ed_keymap *k, int act, int slot, const ed_combo *c);

#endif
