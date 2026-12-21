/* t_bind.c - tests for the key map (cmd/bind.h). */
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "cmd/bind.h"

static void nop(void *ctx, int arg)
{
    (void)ctx;
    (void)arg;
}

static const ed_cmd tab[] = {
    { "save", ED_CMD_PUSH, 0, nop, NULL, NULL },
    { "saveAs", ED_CMD_PUSH, 0, nop, NULL, NULL },
    { "erase", ED_CMD_PUSH, 0, nop, NULL, NULL },
    { "line", ED_CMD_RADIO, 0, nop, NULL, NULL },
    { "top", ED_CMD_PUSH, 0, nop, NULL, NULL },
    { "move", ED_CMD_RADIO, 0, nop, NULL, NULL }
};

static const char *fmt(const char *in)
{
    static char buf[80];
    ed_combo c;

    if (!ed_combo_parse(in, &c))
        return "?";
    ed_combo_format(&c, buf, sizeof buf);
    return buf;
}

static const char *lab(const char *in)
{
    static char buf[80];
    ed_combo c;

    if (!ed_combo_parse(in, &c))
        return "?";
    ed_combo_label(&c, buf, sizeof buf);
    return buf;
}

/* the words a caller has for some keys (the program: X resources) */
static const char *tword(const char *name)
{
    static const char *const w[] = {
        "KP", "Keypad", "Next", "Page Down", "Button1", "Left Button",
        "Button4", "Wheel Up", "Ndof", "3D Mouse", "Ndof_panzoom",
        "Pan/Zoom", NULL
    };
    int i;

    for (i = 0; w[i] != NULL; i += 2)
        if (strcmp(w[i], name) == 0)
            return w[i + 1];
    return NULL;
}

static int refused(const char *in, const char *act)
{
    ed_combo c;

    if (!ed_combo_parse(in, &c))
        return -1;
    return ed_combo_refused(&c, ed_bind_action(act));
}

static void t_combo(void)
{
    ed_combo c;

    ED_CHECK_STR(fmt("Ctrl+Shift+S"), "Ctrl+Shift+s");
    ED_CHECK_STR(fmt(" shift + ctrl + s "), "Ctrl+Shift+s");
    ED_CHECK_STR(fmt("control+mod1+F12"), "Ctrl+Alt+F12");
    ED_CHECK_STR(fmt("kp_7"), "KP_7");
    ED_CHECK_STR(fmt("prior"), "Prior");
    ED_CHECK_STR(fmt("Alt+button1"), "Alt+Button1");
    ED_CHECK_STR(fmt("Ndof:FIT"), "Ndof:fit");
    ED_CHECK_STR(fmt("none"), "none");
    ED_CHECK_STR(fmt(""), "none");
    ED_CHECK_STR(fmt("Hyper+s"), "?");
    ED_CHECK_STR(fmt("Button0"), "?");
    ED_CHECK_STR(fmt("Ndof:nope"), "?");
    ED_CHECK_STR(fmt("NoSuchKey"), "?");
    /* with no words from the caller: the names */
    ED_CHECK_STR(lab("Next"), "Next");
    ED_CHECK_STR(lab("Alt+Button1"), "Alt+Button1");
    ED_CHECK_STR(lab("Ndof:panzoom"), "Ndof panzoom");
    ED_CHECK_STR(lab("bracketleft"), "[");
    ed_bind_word = tword;
    ED_CHECK_STR(lab("Ctrl+Shift+s"), "Ctrl+Shift+S");
    ED_CHECK_STR(lab("KP_7"), "Keypad 7");
    ED_CHECK_STR(lab("Next"), "Page Down");
    ED_CHECK_STR(lab("Alt+Button1"), "Alt+Left Button");
    ED_CHECK_STR(lab("Button4"), "Wheel Up");
    ED_CHECK_STR(lab("Ndof:panzoom"), "3D Mouse Pan/Zoom");
    ED_CHECK_STR(lab("none"), "");
    ED_CHECK_STR(lab("Button2"), "Button2");
    ed_bind_word = NULL;
    ED_CHECK(ed_combo_parse("Ctrl+s", &c) && c.src == ED_BS_KEY &&
             c.mods == ED_KM_CTRL && c.code == 's');
    ED_CHECK(ed_bind_nkeys() > 100 && ed_bind_key_at(0)->c.code == 'a');
}

static void t_refused(void)
{
    ED_CHECK(refused("s", "save") == ED_CR_OK);
    ED_CHECK(refused("5", "save") == ED_CR_TYPING);
    ED_CHECK(refused("Shift+apostrophe", "save") == ED_CR_TYPING);
    ED_CHECK(refused("Ctrl+5", "save") == ED_CR_OK);
    ED_CHECK(refused("KP_5", "save") == ED_CR_OK);
    ED_CHECK(refused("Return", "save") == ED_CR_FIXED);
    ED_CHECK(refused("Left", "save") == ED_CR_FIXED);
    ED_CHECK(refused("Ctrl+Left", "save") == ED_CR_OK);
    ED_CHECK(refused("Button1", "save") == ED_CR_TOOL);
    ED_CHECK(refused("Ctrl+Button1", "orbitDrag") == ED_CR_TOOL);
    ED_CHECK(refused("Alt+Button1", "orbitDrag") == ED_CR_OK);
    ED_CHECK(refused("Ctrl+Alt+Shift+s", "save") == ED_CR_MODS);
    ED_CHECK(refused("o", "orbitDrag") == ED_CR_MOUSE);
    ED_CHECK(refused("Button4", "orbitDrag") == ED_CR_MOUSE);
    ED_CHECK(refused("Button4", "wheelZoomIn") == ED_CR_OK);
    ED_CHECK(refused("Button8", "save") == ED_CR_OK);
}

static void t_map(void)
{
    ed_keymap k, k2;
    ed_combo c;
    char buf[80];
    int slot = -1, sv = ed_bind_action("save"), sa = ed_bind_action("saveAs");
    int top = ed_bind_action("top"), mv = ed_bind_action("move");

    ED_CHECK(ed_bind_nactions() == 6 + ED_MA_COUNT);
    ED_CHECK(ed_bind_mouse_action(ed_bind_action("panDrag")) == ED_MA_PAN);
    ED_CHECK(ed_bind_mouse_action(sv) == -1);
    ED_CHECK(ed_km_init(&k));
    ed_km_preset(&k, ED_KP_ETCHDOWN);
    ed_combo_parse("Ctrl+Shift+s", &c);
    ED_CHECK(ed_km_find(&k, &c, &slot) == sa && slot == 0);
    ed_km_text(&k, top, buf, sizeof buf);
    ED_CHECK_STR(buf, "Ctrl+2, Ndof:top");
    ed_km_text(&k, ed_bind_action("orbitDrag"), buf, sizeof buf);
    ED_CHECK_STR(buf, "Button2, Alt+Button1");
    ED_CHECK(ed_km_is_preset(&k, sv) && ed_km_is_preset(&k, top));

    /* taken from another action */
    ED_CHECK(ed_km_put(&k, sv, 1, &c) == sa);
    ED_CHECK(ED_KM_AT(&k, sa, 0).src == ED_BS_NONE);
    ED_CHECK(ed_km_find(&k, &c, &slot) == sv && slot == 1);
    ED_CHECK(!ed_km_is_preset(&k, sv) && !ed_km_is_preset(&k, sa));
    ED_CHECK(ed_km_put(&k, sv, 0, &c) == -1);      /* its own: moves */
    ED_CHECK(ed_km_find(&k, &c, &slot) == sv && slot == 0);

    /* the text form, as the settings file has it */
    ED_CHECK(ed_km_set_text(&k, sa, "F12, Ctrl+Alt+s"));
    ed_km_text(&k, sa, buf, sizeof buf);
    ED_CHECK_STR(buf, "F12, Ctrl+Alt+s");
    ED_CHECK(ed_km_set_text(&k, sa, "none"));
    ed_km_text(&k, sa, buf, sizeof buf);
    ED_CHECK_STR(buf, "none");
    ED_CHECK(!ed_km_set_text(&k, sa, "5, F2"));    /* 5 is typing */
    ed_km_text(&k, sa, buf, sizeof buf);
    ED_CHECK_STR(buf, "none, F2");

    /* presets */
    ed_km_preset(&k, ED_KP_BLENDER);
    ed_combo_parse("g", &c);
    ED_CHECK(ed_km_find(&k, &c, NULL) == mv && k.preset == ED_KP_BLENDER);
    ed_km_text(&k, top, buf, sizeof buf);
    ED_CHECK_STR(buf, "KP_7, Ndof:top");
    ed_km_preset(&k, ED_KP_MAYA);
    ed_km_text(&k, ed_bind_action("orbitDrag"), buf, sizeof buf);
    ED_CHECK_STR(buf, "Alt+Button1");
    ed_combo_parse("w", &c);
    ED_CHECK(ed_km_find(&k, &c, NULL) == mv);

    k2.b = NULL;
    k2.n = 0;
    ED_CHECK(ed_km_copy(&k2, &k) && k2.preset == ED_KP_MAYA &&
             ed_km_is_preset(&k2, mv));
    ed_km_free(&k2);
    ed_km_free(&k);
}

void t_bind(void)
{
    ed_cmd_register(tab, (int)(sizeof tab / sizeof tab[0]), NULL);
    t_combo();
    t_refused();
    t_map();
    ed_cmd_register(NULL, 0, NULL);
}
