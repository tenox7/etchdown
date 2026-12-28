/*
 * drive.c - eddrive, the headless driver.  It runs the real model, tools,
 * inference and scene builder without X, from a script, and prints what
 * a user would see: the hint, the Measurements box, the tooltips, the
 * model.  "shot" draws the view with the software backend into a PPM.
 *
 *   eddrive [-q] [script]        (standard input without a script)
 *
 * One command per line; # starts a comment.  A point POS is "x,y" in
 * pixels, or "@x,y,z" a world point (mm) where the camera shows it.
 * MODS is shift, ctrl, alt or a sum like ctrl+shift.
 *
 *   size W H           view size (800 600)
 *   view NAME          iso top front right back left bottom
 *   extents | ortho 0|1 | orbit DX DY | pan DX DY | zoom F
 *   tool NAME          select line eraser rect circle polygon arc push
 *                      move rotate tape scale protractor offset follow
 *                      union intersect subtract trim split shell bucket
 *                      dimension
 *   move POS [MODS]    the pointer moves
 *   click POS [MODS] | dclick, tclick (double, triple) | press POS |
 *   release POS
 *   drag POS POS [MODS] [STEPS]
 *   type TEXT          the Measurements box, then Enter
 *   key left|right|up|down
 *   esc | undo | redo | erase | group | explode | enter | leave
 *   component [NAME] | unique | rename NAME   Make Component, Make
 *                      Unique, the selected one's definition renamed
 *   material NAME RRGGBB | material -   the Paint Bucket's material
 *   material new NAME RRGGBB | material edit NAME NEW RRGGBB |
 *   material delete NAME   the Materials window (NAME: one word)
 *   tag new NAME | tag set NAME|- | tag hide|show|delete NAME |
 *   tag rename OLD NEW   the Tags window (NAME: one word here)
 *   hide | unhide     Edit > Hide (the selected groups), Unhide All
 *   new               File > New
 *   import FILE [raw] File > Import: STL, OBJ, 3MF (raw: no merging)
 *   outline           print the Outliner's rows
 *   olpick N [open]   a click (double-click) on the Outliner's row N
 *   reverse | delguides
 *   copy | cut | paste (the Paste tool) | pastehere (Paste in Place)
 *   inspect            the Solid Check's list: the one selected
 *                      group's set, else the context's
 *   fix N|all          fix its issue N (from 0), or every one
 *   select all|none | hidden 0|1 | ask yes|no | units mm|cm|m|in|ft
 *   rest               the pointer rests (inference memory)
 *   bed XxYxZ | bed 0  the printer bed (none at start), drawn in shots
 *   banana 1 | banana 0   the scale figure in shots (none at start)
 *   drop | center      Drop to Bed, Center on Bed
 *   state | info | dump [FILE] | shot FILE | echo TEXT
 *   where POS          print the pixel of a point
 *   style wire|hidden|shaded|mono   the face style of shots (wire)
 *   style xray 0|1 | style back 0|1   X-ray, Back Edges
 *   style quick 0|1    shots as quick frames (the plane tree, no depth)
 *   style prune 0|1    ... that leave out what is out of view (1)
 *   style cull 0|1     shots without the far sides of solids (1)
 *   bench N            draw N frames, turning: the time per frame
 *   bpp 1|2|4          bytes a pixel for bench (shot and expect pixel
 *                      need 4)
 *   scene NAME         a test scene as the model (testscn.c)
 *   save FILE | open FILE      the model (and the view) as .etd
 *   export stl|stla|obj|3mf FILE   binary STL, ASCII STL, OBJ (meters,
 *                      Y up), 3MF
 *   export stlsel FILE  binary STL of the selection only
 *   remove FILE
 *   expect counts V E F | expect vcb TEXT | expect tip TEXT
 *   expect notip TEXT  no tooltip with that text
 *   expect hint NAME | expect valid | expect refused 0|1
 *   expect sel N | expect groups N | expect info TEXT
 *   expect dims N      dimensions in the context
 *   expect row N [*]TEXT   the Outliner's row N (* : the current one)
 *   expect solid yes|no   what the Solid Check says
 *   expect issues TEXT    its list as "hole 4, stray 2" ("none")
 *   expect profiles N  soft edges drawn on the outline (silhouettes)
 *   expect vertex X,Y,Z  a vertex there (to 1e-6 mm), in the context
 *   expect box X0,Y0,Z0 X1,Y1,Z1  the world box around the whole model
 *   expect path TEXT   the breadcrumb ("" at the top)
 *   expect oriented    no face turned inside out against a neighbor
 *   expect pixel POS #RRGGBB [TOL]   the picture's color there (TOL 24;
 *                      the best of the 3 x 3 pixels around)
 *   expect patch POS #RRGGBB [TOL]   ... and of all the 7 x 7 pixels
 *                      around: no line crosses there
 *   expect stroke POS POS #RRGGBB [TOL]   a line of that color from the
 *                      one to the other, with no gap
 *   expect pruned 0|1  the last quick shot left branches out of view out
 *   expect inside 0|1  the eye is in a closed solid, or a hair from
 *                      one (glview.h: then no face is culled)
 *   expect behind 0|1  points of the model are behind the eye
 *   expect closed N    open edges of the exported mesh (0: every solid
 *                      closed)
 *   intersect model|sel|ctx   Intersect Faces with ...
 *   solid OP   Solid Tools on the selected groups: union, intersect,
 *              shell; subtract, trim, split (two: the older cuts)
 *   expect print WORDS    the print check of the exported STL, as
 *                         "open 4 crossing 2" ("none"); print3mf: 3MF
 *   expect samefile A B   the two files hold the same bytes
 *   expect samepic A B [N]   two shots: at most N pixels differ (0)
 *   expect badfile FILE   opening it is refused (the model stays)
 *
 * Exit status: 0 all expectations held, 1 one failed, 2 a bad script.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"
#include "doc/outline.h"
#include "io/stlin.h"
#include "io/meshin.h"
#include "view/pick.h"
#include "view/nav.h"
#include "render/msnap.h"
#include "render/scene.h"
#include "render/glview.h"
#include "render/r_soft.h"
#include "render/testscn.h"
#include "io/etd.h"
#include "io/export.h"
#include "io/pcheck.h"
#include "doc/solidop.h"
#include "doc/material.h"
#include "geom/solid.h"

static ed_model    M, CLIP;
static ed_icache   IC;
static ed_camera   CAM, LCAM;
static ed_tctx     C;
static ed_msnap    MS;
static ed_scene    SCN;
static ed_style    ST;
static ed_backend *BE;
static const ed_tool *T;
static int W = 800, H = 600, HIDDEN, ANSWER = 1, QUIET, FAILS, LINE;
static int STYLE = ED_STYLE_WIRE;       /* shots: Wireframe by default */
static int XRAY, BACKE;                 /* ... X-ray, Back Edges */
static int QUICK;                       /* ... as quick frames */
static ed_v3 BED;                       /* "bed": the printer bed, mm */

static const char *const hint_nm[ED_HINT_COUNT] = {
    "select", "line0", "line1", "eraser", "orbit", "pan", "zoom",
    "refused", "badvalue", "rect0", "rect1", "circle0", "circle1",
    "poly0", "poly1", "arc0", "arc1", "arc2", "push0", "push1", "move0",
    "move1", "rot0", "rot1", "rot2", "tape0", "tape1", "scale0", "scale1",
    "prot0", "prot1", "prot2", "offset0", "offset1", "paste", "pushlim",
    "follow0", "follow1", "solid0", "solid1", "cut0", "cut1", "notsolid",
    "solidempty", "solidfail", "nocut", "paint", "dim0", "dim1", "dim2",
    "sect0", "sect1", "arcc0", "arcc1", "arcc2", "arct0", "arct1", "arct2",
    "dim3"
};
static const char *const label_nm[ED_VL_COUNT] = {
    "Measurements", "Length", "Dimensions", "Radius", "Sides", "Bulge",
    "Distance", "Angle", "Scale"
};
static const char *tips[ED_INF_COUNT];
static const char *const tip_words[] = {
    "", "Endpoint", "Midpoint", "On Edge", "On Face", "On Red Axis",
    "On Green Axis", "On Blue Axis", "Origin", "On Line", "Center",
    "From Point", "Parallel to Edge", "Perpendicular to Edge",
    "Guide Point", "On Line", "Intersection", "Section Point",
    "On Section Cut", "On Section", NULL
};
static const char *const stips[ED_ST_COUNT] = {
    "Square", "Golden Section", "Half Circle", "Tangent to Edge"
};

static const struct {
    const char    *name;
    const ed_tool *t;
} tools[] = {
    { "select", &ed_tool_select }, { "line", &ed_tool_line },
    { "eraser", &ed_tool_eraser }, { "rect", &ed_tool_rect },
    { "circle", &ed_tool_circle }, { "polygon", &ed_tool_polygon },
    { "arc", &ed_tool_arc }, { "push", &ed_tool_pushpull },
    { "move", &ed_tool_move }, { "rotate", &ed_tool_rotate },
    { "tape", &ed_tool_tape }, { "scale", &ed_tool_scale },
    { "orbit", &ed_tool_orbit }, { "pan", &ed_tool_pan },
    { "zoom", &ed_tool_zoom }, { "protractor", &ed_tool_protractor },
    { "offset", &ed_tool_offset }, { "follow", &ed_tool_follow },
    { "union", &ed_tool_union }, { "intersect", &ed_tool_intersect },
    { "subtract", &ed_tool_subtract }, { "trim", &ed_tool_trim },
    { "split", &ed_tool_split }, { "shell", &ed_tool_shell },
    { "bucket", &ed_tool_bucket }, { "dimension", &ed_tool_dim },
    { "section", &ed_tool_sect }, { "arcc", &ed_tool_arcc },
    { "arc3", &ed_tool_arc3 },
    { NULL, NULL }
};

static const char *const view_nm[ED_VIEW_COUNT] = {
    "iso", "top", "front", "right", "back", "left", "bottom"
};

/* ---- set-up -------------------------------------------------------- */

static int ask(ed_tctx *c, int what)
{
    ED_UNUSED(c);
    if (!QUIET)
        printf("  ask %d: %s\n", what, ANSWER ? "yes" : "no");
    return ANSWER;
}

static void setup(void)
{
    int i;

    for (i = 0; i < ED_INF_COUNT && tip_words[i] != NULL; i++)
        tips[i] = tip_words[i];
    ed_md_init(&M);
    ed_md_init(&CLIP);
    M.checks = 1;
    ed_inf_init(&IC);
    ed_ms_init(&MS);
    ed_scn_init(&SCN);
    ed_cam_init(&CAM);
    CAM.dist = 400.0;
    ed_cam_update(&CAM, W, H);
    ST.axes = 1;
    ST.ground = 1;
    BE = ed_sw_create(W, H);
    memset(&C, 0, sizeof C);
    C.m = &M;
    C.ic = &IC;
    C.tips = tips;
    C.stips = stips;
    C.ap = 5.0;
    C.ask = ask;
    C.clip = &CLIP;
    T = &ed_tool_select;
    ed_tl_setup(&C, &CAM, &LCAM, W, H);
    T->activate(&C);
}

static void ctx(void)
{
    ed_plane pl;

    ed_tl_setup(&C, &CAM, &LCAM, W, H);
    C.hidden = HIDDEN;
    IC.faces = STYLE != ED_STYLE_WIRE && !XRAY && !BACKE;
    /* the section cut's lines and caps for the inference, as the
       viewport gives them */
    if (!C.nocut && ed_md_sect_plane(&M, &pl)) {
        MS.nocut = 0;
        ed_ms_build(&MS, &M, HIDDEN, C.hface);
        ed_ms_cut_infer(&MS, &M, &IC);
    } else {
        ed_ms_cut_infer(NULL, &M, &IC);
    }
}

/* ---- output -------------------------------------------------------- */

static void status(void)
{
    ed_eset *s = M.as;
    int i;

    if (QUIET)
        return;
    printf("  [%s] %s: %s |", hint_nm[C.hint], label_nm[C.label], C.vcb);
    for (i = 0; i < C.nov; i++)
        if (C.ov[i].kind == ED_OV_TEXT && C.ov[i].text != NULL &&
            C.ov[i].text[0] != '\0')
            printf(" \"%s\"", C.ov[i].text);
    printf(" | v%d e%d f%d", ed_g_count(s, ED_GV), ed_g_count(s, ED_GE),
           ed_g_count(s, ED_GF));
    if (ed_g_count(s, ED_GI) > 0)
        printf(" g%d", ed_g_count(s, ED_GI));
    if (M.npath > 0)
        {
            char pb[256];
            ed_md_path_text(&M, "Model", "Group", " > ", pb, sizeof pb);
            printf(" (in %s)", pb);
        }
    if (M.nsel > 0)
        printf(" | sel %d", M.nsel);
    if (C.refused)
        printf(" | REFUSED: %s", M.err);
    printf("\n");
}

static void fail(const char *fmt, const char *a, const char *b)
{
    printf("FAIL line %d: ", LINE);
    printf(fmt, a, b);
    printf("\n");
    FAILS++;
}

static int invalid(char *msg, int msz)
{
    int k;

    for (k = 0; k < M.nsets; k++)
        if (ed_g_validate(M.sets[k], msg, msz))
            return 1;
    return 0;
}

/* Edges where exactly two faces meet and both run the edge the same
   way: one of the faces is turned inside out, in every set. */
static int misoriented(void)
{
    ed_eset *s;
    const ed_gedge *e;
    ed_h c1, c2;
    int k, i, n = 0;

    for (k = 0; k < M.nsets; k++) {
        s = M.sets[k];
        for (i = 1; i < ED_GN(s, ED_GE); i++) {
            e = ED_GEP(s, i);
            if (!(e->fl & ED_ALIVE) || (c1 = e->c) == 0 ||
                (c2 = ED_GCP(s, c1)->rn) == c1 || ED_GCP(s, c2)->rn != c1)
                continue;
            if ((ED_GCP(s, c1)->fl & ED_C_REV) ==
                (ED_GCP(s, c2)->fl & ED_C_REV))
                n++;
        }
    }
    return n;
}

/* 3:3:2 pixels with a 4 x 4 dither, about what an 8-bit display gets */
static void paint8(void *c, unsigned long rgb, ed_paint *o)
{
    static const int d[16] = {
        0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
    };
    int i, r = (int)(rgb >> 16) & 255, g = (int)(rgb >> 8) & 255;
    int b = (int)rgb & 255;

    ED_UNUSED(c);
    for (i = 0; i < 16; i++)
        o->p[i] = (ed_u32)(((r * 7 + d[i] * 16) / 255 << 5) |
                           ((g * 7 + d[i] * 16) / 255 << 2) |
                           ((b * 3 + d[i] * 16) / 255));
}

/* 5:6:5 */
static void paint16(void *c, unsigned long rgb, ed_paint *o)
{
    int i;

    ED_UNUSED(c);
    for (i = 0; i < 16; i++)
        o->p[i] = (ed_u32)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x7E0) |
                           ((rgb >> 3) & 0x1F));
}

static void format(int bpp)
{
    ed_sw_format(BE, bpp, bpp == 1 ? paint8 : bpp == 2 ? paint16 : NULL,
                 NULL);
}

/* n frames, turning 3 degrees each: the time a frame takes */
static void bench(int n)
{
    ed_bg bg;
    double t0, t, t1, tb = 0.0, tf = 0.0, tl = 0.0, tc = 0.0;
    int i, k, nr = 0, dr[4 * 256];
    long area = 0;

    ed_ms_build(&MS, &M, HIDDEN, C.hface);
    ed_ms_attach(&MS, &SCN, HIDDEN);
    t0 = ed_time_ms();
    for (k = 0; k < n; k++) {
        ed_cam_orbit(&CAM, 3.0 * 3.14159265358979 / 180.0, 0.0);
        ed_cam_update(&CAM, W, H);
        ed_ms_profile(&MS, &CAM);
        ed_ms_dims(&MS, &CAM);
        ed_scn_build(&SCN, &CAM, &ST, 0, &bg);
        BE->style = STYLE;
        BE->xray = XRAY;
        BE->backedges = BACKE;
        if (QUICK && BE->quick != NULL)
            do
                i = BE->quick(BE, &CAM, &MS.allf);
            while (i < 0);
        t1 = ed_time_ms();
        BE->begin(BE, &CAM, &bg);
        tb += ed_time_ms() - t1;
        t1 = ed_time_ms();
        ed_scn_faces(&SCN, BE, &MS.allf);
        BE->polys(BE, &MS.faces);
        tf += ed_time_ms() - t1;
        t1 = ed_time_ms();
        for (i = 0; i < SCN.nb; i++)
            BE->lines(BE, &SCN.b[i]);
        tl += ed_time_ms() - t1;
        t1 = ed_time_ms();
        BE->compose(BE, NULL, 0);
        tc += ed_time_ms() - t1;
        nr = ed_sw_damage(BE, dr, 256);
        for (i = 0, area = 0; i < nr; i++)
            area += (long)dr[4 * i + 2] * dr[4 * i + 3];
    }
    t = ed_time_ms() - t0;
    if (n < 1)
        n = 1;
    printf("  bench: %d frames of %d x %d, %d faces, %.1f ms each "
           "(clear %.1f, faces %.1f, lines %.1f, compose %.1f); the last "
           "changed %d%% of the view, %d rectangles\n", n, W, H,
           MS.allf.np, t / n, tb / n, tf / n, tl / n, tc / n,
           (int)(100 * area / ((long)W * H)), nr);
}

static void shot(const char *path)
{
    ed_bg bg;
    static ed_oitem ov[ED_TOOL_OV + 64];      /* > 8 KB: not on the stack
                                                 (HP as warns) */
    int i, n;

    ed_ms_build(&MS, &M, HIDDEN, C.hface);
    ed_ms_attach(&MS, &SCN, HIDDEN);
    ed_cam_update(&CAM, W, H);
    ed_ms_profile(&MS, &CAM);
    ed_ms_dims(&MS, &CAM);
    ed_scn_build(&SCN, &CAM, &ST, 0, &bg);
    BE->style = STYLE;
    BE->xray = XRAY;
    BE->backedges = BACKE;
    /* a quick frame: the backend makes its plane tree first */
    if (QUICK && BE->quick != NULL) {
        do
            i = BE->quick(BE, &CAM, &MS.allf);
        while (i < 0);
        if (i == 0)
            fail("no quick frame here%s%s", "", "");
    }
    BE->begin(BE, &CAM, &bg);
    ed_scn_faces(&SCN, BE, &MS.allf);
    BE->polys(BE, &MS.faces);
    for (i = 0; i < SCN.nb; i++)
        BE->lines(BE, &SCN.b[i]);
    n = ed_ms_marks(&MS, &CAM, ov, 64);
    for (i = 0; i < C.nov; i++)
        ov[n++] = C.ov[i];
    BE->compose(BE, ov, n);
    if (path == NULL)
        return;                 /* only the picture, for expect pixel */
    if (!ed_sw_write_ppm(BE, path))
        fail("can't write %s%s", path, "");
    else if (!QUIET)
        printf("  wrote %s\n", path);
}

/* ---- input --------------------------------------------------------- */

static int pos(const char *t, int *x, int *y)
{
    double a, b, c, sx, sy;

    if (t == NULL)
        return 0;
    if (t[0] == '@') {
        if (sscanf(t + 1, "%lf,%lf,%lf", &a, &b, &c) != 3)
            return 0;
        ed_cam_update(&CAM, W, H);
        if (!ed_cam_project(&CAM, ed_v3_make(a, b, c), &sx, &sy))
            return 0;
        *x = (int)floor(sx + 0.5);
        *y = (int)floor(sy + 0.5);
        return 1;
    }
    return sscanf(t, "%d,%d", x, y) == 2;
}

static int mods(const char *t)
{
    int m = 0;

    if (t == NULL)
        return 0;
    if (strstr(t, "shift") != NULL)
        m |= ED_TM_SHIFT;
    if (strstr(t, "ctrl") != NULL)
        m |= ED_TM_CTRL;
    if (strstr(t, "alt") != NULL)
        m |= ED_TM_ALT;
    return m;
}

static void set_tool(const ed_tool *t);

static void ev(int type, int x, int y, int md, int clicks)
{
    ed_tev e;

    e.type = type;
    e.x = x;
    e.y = y;
    e.mods = md;
    e.clicks = clicks;
    if (type == ED_TE_PRESS)
        C.refused = 0;
    ctx();
    T->event(&C, &e);
    ed_md_notify(&M);
    if (C.next != NULL)                 /* as the viewport: Paste ends */
        set_tool(C.next);
}

static void cancel(void)
{
    ctx();
    T->cancel(&C);
}

static void set_tool(const ed_tool *t)
{
    cancel();
    T = t;
    C.refused = 0;
    C.next = NULL;
    ctx();
    T->activate(&C);
    if (C.next != NULL) {
        t = C.next;
        set_tool(t);
    }
}

/* the camera moved: the tool's feedback follows (as the viewport) */
static void refresh(void)
{
    ctx();
    T->refresh(&C);
}

static ed_h one_group(void)
{
    ed_h h = 0;
    int i;

    if (M.nsel != 1)
        return 0;
    for (i = 1; i < ED_GN(M.as, ED_GI); i++)
        if (ed_md_sel(&M, ED_SK_INST, (ed_h)i))
            h = (ed_h)i;
    return h;
}

/* the Solid Check's set and its list as text */
static int insp_set(void)
{
    ed_h g = one_group();

    if (g != 0 && (int)ED_GIP(M.as, g)->def < M.nsets)
        return (int)ED_GIP(M.as, g)->def;
    return M.asid;
}

static int inspect(char *out, size_t n)
{
    static const char *const nm[ED_SI_KINDS] = {
        "stray", "hole", "inner", "flap", "reversed", "shared", "twisted",
        "crossing",
        "groups"
    };
    ed_sreport r;
    size_t l = 0;
    int i, solid;

    ed_sd_check(M.sets[insp_set()], &r);
    out[0] = '\0';
    for (i = 0; i < r.n; i++) {
        ed_snprintf(out + l, n - l, "%s%s %d", i ? ", " : "",
                    nm[r.is[i].kind], r.is[i].n);
        l = strlen(out);
    }
    if (r.n == 0)
        ed_strlcpy(out, "none", n);
    solid = r.solid;
    ed_sd_free(&r);
    return solid;
}

static void info(ed_sbuf *b)
{
    ed_sb_clear(b);
    ed_info_text(&M, NULL, b);
}

/* ---- commands ------------------------------------------------------ */

#define NTOK 8

static int run(char *line)
{
    char *tok[NTOK], *rest, *p, msg[200], rbuf[512];
    int n = 0, x, y, x1, y1, i, k, v[3];
    ed_sbuf b;
    ed_vcb val;
    ed_gopt o;
    ed_h g;

    p = line + strspn(line, " \t");
    if (*p == '\0' || *p == '#')
        return 1;
    if (!QUIET)
        printf("> %s\n", p);
    /* the words after the first, untouched: for type, echo, expect */
    rest = p + strcspn(p, " \t");
    rest += strspn(rest, " \t");
    ed_snprintf(rbuf, sizeof rbuf, "%s", rest);
    rest = rbuf;
    while (n < NTOK && *p != '\0') {
        tok[n++] = p;
        p += strcspn(p, " \t");
        if (*p == '\0')
            break;
        *p++ = '\0';
        p += strspn(p, " \t");
    }
    for (i = n; i < NTOK; i++)
        tok[i] = NULL;

#define IS(s) (strcmp(tok[0], s) == 0)
    if (IS("echo")) {
        printf("%s\n", rest);
    } else if (IS("style") && (n == 2 || n == 3)) {
        if (strcmp(tok[1], "wire") == 0)
            STYLE = ED_STYLE_WIRE;
        else if (strcmp(tok[1], "hidden") == 0)
            STYLE = ED_STYLE_HIDDEN;
        else if (strcmp(tok[1], "shaded") == 0)
            STYLE = ED_STYLE_SHADED;
        else if (strcmp(tok[1], "mono") == 0)
            STYLE = ED_STYLE_MONO;
        else if (strcmp(tok[1], "xray") == 0 && n == 3)
            XRAY = atoi(tok[2]);
        else if (strcmp(tok[1], "back") == 0 && n == 3)
            BACKE = atoi(tok[2]);
        else if (strcmp(tok[1], "quick") == 0 && n == 3)
            QUICK = atoi(tok[2]);
        else if (strcmp(tok[1], "prune") == 0 && n == 3)
            ed_sw_prune(BE, atoi(tok[2]));
        else if (strcmp(tok[1], "cull") == 0 && n == 3)
            ed_sw_cull(BE, atoi(tok[2]));
        else if (strcmp(tok[1], "cuts") == 0 && n == 3)
            MS.nocut = C.nocut = !atoi(tok[2]);     /* View > Section Cuts */
        else if (strcmp(tok[1], "sects") == 0 && n == 3)
            MS.nosym = C.nosect = !atoi(tok[2]);    /* ... Section Planes */
        else
            return 0;
    } else if (IS("scene") && n == 2) {
        if (!ed_ts_model(&M, tok[1]))
            return 0;
        ed_md_changed(&M, ED_MD_GEOM);
        refresh();
    } else if (IS("bpp") && n == 2) {
        format(atoi(tok[1]));
    } else if (IS("bench") && n == 2) {
        bench(atoi(tok[1]));
    } else if (IS("where") && n == 2) {
        if (!pos(tok[1], &x, &y))
            return 0;
        printf("  %s is at pixel %d,%d\n", tok[1], x, y);
    } else if (IS("size") && n == 3) {
        W = atoi(tok[1]);
        H = atoi(tok[2]);
        BE->resize(BE, W, H);
        refresh();
    } else if (IS("view") && n == 2) {
        for (i = 0; i < ED_VIEW_COUNT; i++)
            if (strcmp(tok[1], view_nm[i]) == 0)
                break;
        if (i == ED_VIEW_COUNT)
            return 0;
        ed_cam_update(&CAM, W, H);
        ed_nav_std(&CAM, i);
        refresh();
    } else if (IS("extents")) {
        ed_ms_build(&MS, &M, HIDDEN, 0);
        ed_cam_update(&CAM, W, H);
        if (MS.mesh.nv > 0)
            ed_nav_fit_pts(&CAM, MS.mesh.v, MS.mesh.nv);
        refresh();
    } else if (IS("ortho") && n == 2) {
        CAM.ortho = atoi(tok[1]) != 0;
        refresh();
    } else if (IS("orbit") && n == 3) {
        ed_cam_orbit(&CAM, -atof(tok[1]) * 0.008, atof(tok[2]) * 0.008);
        refresh();
    } else if (IS("pan") && n == 3) {
        ed_cam_update(&CAM, W, H);
        ed_nav_pan(&CAM, atof(tok[1]), atof(tok[2]));
        refresh();
    } else if (IS("zoom") && n == 2) {
        ed_cam_update(&CAM, W, H);
        ed_nav_zoom_about(&CAM, CAM.target, atof(tok[1]));
        refresh();
    } else if (IS("tool") && n == 2) {
        for (i = 0; tools[i].name != NULL; i++)
            if (strcmp(tok[1], tools[i].name) == 0)
                break;
        if (tools[i].name == NULL)
            return 0;
        set_tool(tools[i].t);
        status();
    } else if (IS("move") && pos(tok[1], &x, &y)) {
        ev(ED_TE_MOTION, x, y, mods(tok[2]), 0);
        status();
    } else if ((IS("click") || IS("dclick") || IS("tclick")) &&
               pos(tok[1], &x, &y)) {
        k = mods(tok[2]);
        n = IS("tclick") ? 3 : IS("dclick") ? 2 : 1;
        ev(ED_TE_MOTION, x, y, k, 0);
        for (i = 1; i <= n; i++) {
            ev(ED_TE_PRESS, x, y, k, i);
            ev(ED_TE_RELEASE, x, y, k, i);
        }
        status();
    } else if ((IS("press") || IS("release")) && pos(tok[1], &x, &y)) {
        ev(IS("press") ? ED_TE_PRESS : ED_TE_RELEASE, x, y, mods(tok[2]),
           1);
        status();
    } else if (IS("drag") && pos(tok[1], &x, &y) && pos(tok[2], &x1, &y1)) {
        k = mods(tok[3]);
        n = tok[4] != NULL ? atoi(tok[4]) : 8;
        if (n < 1)
            n = 1;
        ev(ED_TE_MOTION, x, y, k, 0);
        ev(ED_TE_PRESS, x, y, k, 1);
        for (i = 1; i <= n; i++)
            ev(ED_TE_MOTION, x + (x1 - x) * i / n, y + (y1 - y) * i / n, k,
               0);
        ev(ED_TE_RELEASE, x1, y1, k, 1);
        status();
    } else if (IS("type") && *rest != '\0') {
        ctx();
        C.refused = 0;
        if (!ed_vcb_parse(rest, M.units, &val) || !T->vcb(&C, &val))
            printf("  bad value\n");
        ed_md_notify(&M);
        status();
    } else if (IS("key") && n == 2) {
        k = strcmp(tok[1], "right") == 0 ? ED_TK_RIGHT :
            strcmp(tok[1], "left") == 0 ? ED_TK_LEFT :
            strcmp(tok[1], "up") == 0 ? ED_TK_UP :
            strcmp(tok[1], "down") == 0 ? ED_TK_DOWN : -1;
        if (k < 0)
            return 0;
        ctx();
        T->key(&C, k);
        status();
    } else if (IS("esc")) {
        cancel();
        if (T == &ed_tool_paste)
            set_tool(&ed_tool_select);
        else if (T == &ed_tool_select && M.npath > 0)
            ed_md_leave(&M);
        status();
    } else if (IS("copy") || IS("cut")) {
        cancel();
        ed_md_new(&CLIP);
        k = ed_md_clip(&M, &CLIP);
        if (!QUIET)
            printf("  clipboard: %d\n", k);
        if (IS("cut") && k > 0 && ed_md_cut(&M) != ED_G_OK)
            C.refused = 1;
        status();
    } else if (IS("paste")) {
        set_tool(&ed_tool_paste);
        status();
    } else if (IS("text3d") && n >= 4) {
        /* text3d SIZE DEPTH TEXT: Tools > 3D Text; then it is placed
           as a paste is */
        cancel();
        p = rest;
        for (i = 0; i < 2; i++) {
            p += strspn(p, " \t");
            p += strcspn(p, " \t");
        }
        p += strspn(p, " \t");
        k = ed_md_text3d(&CLIP, p, atof(tok[1]), atof(tok[2]));
        if (k != ED_G_OK) {
            C.refused = 1;
            if (!QUIET)
                printf("  no text: %s\n", k == ED_G_FAIL ? ed_g_why : "-");
        } else {
            set_tool(&ed_tool_paste);
        }
        status();
    } else if (IS("pastehere")) {
        cancel();
        ctx();
        C.refused = ed_tl_paste_in_place(&C) == ED_G_FAIL;
        ed_md_notify(&M);
        status();
    } else if (IS("undo") || IS("redo")) {
        cancel();
        if (IS("undo"))
            ed_md_undo(&M);
        else
            ed_md_redo(&M);
        status();
    } else if (IS("erase")) {
        cancel();
        if (ed_md_erase_sel(&M) != ED_G_OK)
            C.refused = 1;
        status();
    } else if (IS("reverse") || IS("delguides")) {
        cancel();
        if ((IS("reverse") ? ed_md_reverse_sel(&M) : ed_md_del_guides(&M))
            != ED_G_OK)
            C.refused = 1;
        status();
    } else if (IS("select") && n == 2) {
        if (strcmp(tok[1], "all") == 0)
            ed_md_sel_all(&M);
        else
            ed_md_sel_clear(&M);
        status();
    } else if (IS("group") || IS("explode") || IS("enter") || IS("leave")) {
        cancel();
        if (IS("group")) {
            if (ed_md_group(&M) == ED_G_FAIL)
                C.refused = 1;
        } else if (IS("leave")) {
            ed_md_leave(&M);
        } else if ((g = one_group()) == 0) {
            printf("  no group selected\n");
        } else if (IS("enter")) {
            ed_md_enter(&M, g);
        } else {
            o.has_eye = 0;
            if (ed_md_explode(&M, g, &o) == ED_G_FAIL)
                C.refused = 1;
        }
        status();
    } else if (IS("component") || IS("unique")) {
        /* component [NAME]: Make Component; unique: Make Unique */
        cancel();
        p = rest;
        k = IS("unique") ? ed_md_unique(&M) :
            ed_md_component(&M, *p != '\0' ? p : NULL);
        if (k == ED_G_FAIL || k == ED_G_SHORT)
            C.refused = 1;
        status();
    } else if (IS("rename") && n >= 2) {
        /* rename NAME: the one selected group's definition */
        cancel();
        p = rest;
        if ((g = one_group()) == 0)
            printf("  no group selected\n");
        else if (ed_md_rename(&M, (int)ED_GIP(M.as, g)->def, p) != ED_G_OK)
            C.refused = 1;
        status();
    } else if (IS("material") && n >= 2) {
        /* material NAME RRGGBB: the Paint Bucket's (- the default);
           material new|edit|delete NAME [RRGGBB]: the Materials window */
        unsigned long rgb = n >= 3 ? strtoul(tok[n - 1], NULL, 16) : 0;
        ed_h mh = n >= 3 ? ed_md_mat_find(&M, tok[2]) : 0;

        cancel();
        M.err[0] = '\0';
        k = ED_G_OK;
        if (strcmp(tok[1], "new") == 0 && n == 4)
            k = ed_md_mat_new(&M, tok[2], rgb) != 0 ? ED_G_OK : ED_G_FAIL;
        else if (strcmp(tok[1], "edit") == 0 && n == 5)
            k = mh != 0 ? ed_md_mat_edit(&M, mh, tok[3], rgb) : ED_G_FAIL;
        else if (strcmp(tok[1], "delete") == 0 && n == 3)
            k = mh != 0 ? ed_md_mat_delete(&M, mh) : ED_G_FAIL;
        else if (strcmp(tok[1], "-") == 0 && n == 2)
            ed_bucket_set(NULL, 0);
        else if (n == 3)
            ed_bucket_set(tok[1], strtoul(tok[2], NULL, 16));
        else
            return 0;
        C.refused = k == ED_G_FAIL;
        status();
    } else if (IS("tag") && n >= 3) {
        ed_h t = ed_md_tag_find(&M, tok[2]);

        cancel();
        M.err[0] = '\0';
        if (strcmp(tok[1], "new") == 0)
            k = ed_md_tag_new(&M, tok[2]) != 0 ? ED_G_OK : ED_G_FAIL;
        else if (strcmp(tok[1], "set") == 0)
            k = strcmp(tok[2], "-") == 0 ? ed_md_tag_assign(&M, 0) :
                t != 0 ? ed_md_tag_assign(&M, t) : ED_G_FAIL;
        else if (t == 0)
            k = ED_G_FAIL;
        else if (strcmp(tok[1], "hide") == 0 || strcmp(tok[1], "show") == 0)
            k = ed_md_tag_show(&M, t, tok[1][0] == 's');
        else if (strcmp(tok[1], "delete") == 0)
            k = ed_md_tag_delete(&M, t);
        else if (strcmp(tok[1], "rename") == 0 && n >= 4)
            k = ed_md_tag_rename(&M, t, tok[3]);
        else
            k = ED_G_FAIL;
        if (k != ED_G_OK)
            C.refused = 1;
        status();
    } else if (IS("hide") || IS("unhide")) {
        cancel();
        if (ed_md_hide(&M, IS("hide")) != ED_G_OK)
            C.refused = 1;
        status();
    } else if (IS("outline")) {
        ed_orow *rows;
        ed_sbuf ob;
        int nr, cur;

        nr = ed_ol_build(&M, &rows);
        cur = ed_ol_current(&M, rows, nr);
        ed_sb_init(&ob);
        for (k = 0; k < nr; k++) {
            ed_ol_text(&M, &rows[k], "Model", "Group", &ob);
            if (!QUIET)
                printf("  %c%d %s\n", k == cur ? '*' : ' ', k, ob.s);
        }
        ed_sb_free(&ob);
        ed_free(rows);
    } else if (IS("olpick") && n >= 2) {
        ed_orow *rows;
        int nr;

        cancel();
        nr = ed_ol_build(&M, &rows);
        k = atoi(tok[1]);
        if (k >= 0 && k < nr)
            ed_ol_pick(&M, &rows[k], n >= 3 && strcmp(tok[2], "open") == 0);
        else
            printf("  no row %d\n", k);
        ed_free(rows);
        status();
    } else if (IS("inspect")) {
        k = inspect(msg, sizeof msg);
        if (!QUIET)
            printf("  %s; %s\n", k ? "solid" : "not a solid", msg);
    } else if (IS("fix") && n == 2) {
        cancel();
        k = ed_md_fix(&M, insp_set(), strcmp(tok[1], "all") == 0 ? -1 :
                      atoi(tok[1]));
        C.refused = k == 0;
        if (!QUIET)
            printf("  fixed: %d\n", k);
        ed_md_notify(&M);
        status();
    } else if (IS("bed") && n == 2) {
        /* bed XxYxZ (0 hides it): the printer bed, drawn in shots */
        BED = ed_v3_make(0.0, 0.0, 0.0);
        if (strcmp(tok[1], "0") != 0 &&
            sscanf(tok[1], "%lfx%lfx%lf", &BED.x, &BED.y, &BED.z) != 3)
            return 0;
        ed_scn_set_bed(&SCN, BED.x, BED.y, BED.z);
        ST.bed = BED.x > 0.0;
    } else if (IS("banana") && n == 2) {
        ST.figure = atoi(tok[1]) != 0;
    } else if ((IS("drop") || IS("center")) && n == 1) {
        cancel();
        ctx();
        k = ed_tl_bed(&C, IS("center"), BED.x, BED.y);
        C.refused = k == ED_G_FAIL;
        if (!QUIET)
            printf("  %s\n", k == ED_G_OK ? "moved" : (k == ED_G_SHORT ?
                   "there already" : "refused"));
        ed_md_notify(&M);
        status();
    } else if (IS("rest")) {
        k = ed_inf_remember(&IC);
        if (!QUIET)
            printf("  %s\n", k ? "remembered" : "-");
    } else if (IS("hidden") && n == 2) {
        HIDDEN = atoi(tok[1]);
        refresh();
    } else if (IS("ask") && n == 2) {
        ANSWER = strcmp(tok[1], "yes") == 0;
    } else if (IS("units") && n == 2) {
        static const char *const un[] = { "mm", "cm", "m", "in", "ft" };

        for (i = 0; i < 5 && strcmp(tok[1], un[i]) != 0; i++)
            ;
        if (i == 5)
            return 0;
        M.units = i;
    } else if (IS("state")) {
        k = QUIET;
        QUIET = 0;
        status();
        QUIET = k;
    } else if (IS("info")) {
        ed_sb_init(&b);
        info(&b);
        printf("%s\n", b.s);
        ed_sb_free(&b);
    } else if (IS("save") && n == 2) {
        char err[300];

        ed_sb_init(&b);
        ed_etd_write(&M, &CAM, &b);
        if (!ed_file_write(tok[1], b.s, b.n, err, sizeof err))
            fail("save: %s%s", err, "");
        ed_sb_free(&b);
    } else if (IS("new")) {
        /* File > New */
        cancel();
        ed_md_new(&M);
        status();
    } else if (IS("open") && n == 2) {
        char *data, err[300];
        size_t len;
        ed_etdinfo inf;

        if (T != NULL)
            T->cancel(&C);
        if (!ed_file_read(tok[1], &data, &len, err, sizeof err)) {
            fail("open: %s%s", err, "");
        } else {
            if (!ed_etd_read(&M, data, len, &inf)) {
                ed_snprintf(err, sizeof err, "line %d: %s", inf.line,
                            inf.err);
                fail("open: %s%s", err, "");
            } else if (inf.has_cam) {
                CAM.target = inf.cam.target;
                CAM.yaw = inf.cam.yaw;
                CAM.pitch = inf.cam.pitch;
                CAM.dist = inf.cam.dist;
                CAM.fov = inf.cam.fov;
                CAM.ortho = inf.cam.ortho;
            }
            ed_free(data);
        }
        refresh();
    } else if (IS("export") && n == 3) {
        ed_xmesh xm;
        char err[300];

        if (strcmp(tok[1], "stlsel") == 0)
            ed_xm_build_sel(&xm, &M);
        else
            ed_xm_build(&xm, &M);
        ed_sb_init(&b);
        if (strcmp(tok[1], "obj") == 0)
            ed_xm_obj(&xm, 1000.0, 1, "m", &b);
        else if (strcmp(tok[1], "glb") == 0 || strcmp(tok[1], "gltf") == 0)
            ed_xm_gltf(&xm, tok[1][2] == 'b', &b);
        else if (strcmp(tok[1], "3mf") == 0)
            ed_xm_3mf(&xm, &b);
        else
            ed_xm_stl(&xm, strcmp(tok[1], "stla") == 0, &b);
        if (!ed_file_write(tok[2], b.s, b.n, err, sizeof err))
            fail("export: %s%s", err, "");
        if (!QUIET)
            printf("  %d triangles, %d open edges\n", xm.nt,
                   ed_xm_open_edges(&xm));
        ed_sb_free(&b);
        ed_xm_free(&xm);
    } else if (IS("intersect") && n == 2) {
        /* intersect model|sel|ctx: Intersect Faces */
        cancel();
        k = ed_md_intersect(&M, strcmp(tok[1], "sel") == 0 ? ED_IX_SEL :
                            strcmp(tok[1], "ctx") == 0 ? ED_IX_CTX :
                            ED_IX_MODEL);
        C.refused = k == ED_G_FAIL;
        if (!QUIET)
            printf("  %s%s\n", k == ED_G_OK ? "cut" : "no cut: ", M.err);
    } else if (IS("solid") && n == 2) {
        /* solid union|intersect|shell: the selected groups; solid
           subtract|trim|split: the two selected, the older first */
        static const char *const nm[ED_SO_COUNT] = {
            "union", "intersect", "subtract", "trim", "split", "shell"
        };
        ed_h g[2];
        int op, ng = 0;

        cancel();
        for (op = 0; op < ED_SO_COUNT && strcmp(nm[op], tok[1]) != 0; op++)
            ;
        if (op == ED_SO_UNION || op == ED_SO_INTERSECT ||
            op == ED_SO_SHELL) {
            k = ed_md_solid_sel(&M, op);
        } else {
            for (i = 1; i < ED_GN(M.as, ED_GI) && ng < 2; i++)
                if (ed_md_sel(&M, ED_SK_INST, (ed_h)i))
                    g[ng++] = (ed_h)i;
            k = ng == 2 && op < ED_SO_COUNT ?
                ed_md_solid(&M, op, g[0], g[1]) : ED_G_FAIL;
        }
        C.refused = k != ED_G_OK;
        if (!QUIET)
            printf("  %s%s\n", k == ED_G_OK ? "done" : "refused: ", M.err);
    } else if (IS("import") && n >= 2) {
        /* import FILE [raw|mesh]: STL, OBJ (meters, Y up) or 3MF as a
           group (raw: triangles, not merged; mesh: Import as Mesh) */
        char err[300], *data;
        size_t len;
        double *tri;
        long nt;
        int nf;

        cancel();
        if (!ed_file_read(tok[1], &data, &len, err, sizeof err)) {
            fail("import: %s%s", err, "");
        } else {
            nt = ed_mesh_parse(data, len, tok[1], 1000.0, 1, &tri, err,
                               sizeof err);
            ed_free(data);
            if (nt < 0) {
                C.refused = 1;
                if (!QUIET)
                    printf("  refused: %s\n", err);
            } else {
                k = ed_md_import_tris(&M, tri, nt, n < 3, n >= 3 &&
                                      strcmp(tok[2], "mesh") == 0,
                                      &nf);
                C.refused = k != ED_G_OK;
                if (!QUIET)
                    printf("  %ld triangles, %d faces\n", nt, nf);
                ed_free(tri);
            }
        }
        status();
    } else if (IS("remove") && n == 2) {
        remove(tok[1]);
    } else if (IS("dump")) {
        FILE *f = n >= 2 ? fopen(tok[1], "w") : stdout;

        if (f == NULL)
            return 0;
        ed_sb_init(&b);
        ed_md_dump(&M, &b);
        fputs(b.s, f);
        if (f != stdout)
            fclose(f);
        ed_sb_free(&b);
    } else if (IS("shot") && n == 2) {
        shot(tok[1]);
    } else if (IS("expect") && n >= 2) {
        if (strcmp(tok[1], "closed") == 0 && n == 3) {
            ed_xmesh xm;

            ed_xm_build(&xm, &M);
            k = ed_xm_open_edges(&xm);
            ed_xm_free(&xm);
            ed_snprintf(msg, sizeof msg, "%d", k);
            if (k != atoi(tok[2]))
                fail("%s open edges, want %s", msg, tok[2]);
        } else if ((strcmp(tok[1], "print") == 0 ||
                    strcmp(tok[1], "print3mf") == 0) && n >= 3) {
            /* expect print WORDS: the print check of the model as an
               STL (print3mf: as 3MF), as ed_pc_text gives it */
            ed_xmesh xm;
            ed_pcheck pc;

            ed_xm_build(&xm, &M);
            ed_pc_check(&xm, tok[1][5] == '\0', ED_G_TOL, &pc);
            ed_xm_free(&xm);
            ed_pc_text(&pc, msg, sizeof msg);
            p = rest + strlen(tok[1]);
            p += strspn(p, " \t");
            if (strcmp(msg, p) != 0)
                fail("print check is \"%s\", not \"%s\"", msg, p);
        } else if (strcmp(tok[1], "badfile") == 0 && n == 3) {
            char *data;
            size_t len;
            ed_etdinfo inf;

            if (ed_file_read(tok[2], &data, &len, NULL, 0)) {
                if (ed_etd_read(&M, data, len, &inf))
                    fail("%s opened%s", tok[2], "");
                else if (!QUIET)
                    printf("  refused: line %d: %s\n", inf.line, inf.err);
                ed_free(data);
            }
        } else if (strcmp(tok[1], "samefile") == 0 && n == 4) {
            char *d1 = NULL, *d2 = NULL;
            size_t l1, l2;

            if (!ed_file_read(tok[2], &d1, &l1, NULL, 0) ||
                !ed_file_read(tok[3], &d2, &l2, NULL, 0) || l1 != l2 ||
                memcmp(d1, d2, l1) != 0)
                fail("%s and %s differ", tok[2], tok[3]);
            ed_free(d1);
            ed_free(d2);
        } else if (strcmp(tok[1], "samepic") == 0 && (n == 4 || n == 5)) {
            /* expect samepic A B [N]: two shots of one size; at most N
               pixels differ (0) */
            char *d1 = NULL, *d2 = NULL;
            size_t l1 = 0, l2 = 0, j;
            long nd = 0;

            if (!ed_file_read(tok[2], &d1, &l1, NULL, 0) ||
                !ed_file_read(tok[3], &d2, &l2, NULL, 0) || l1 != l2) {
                fail("%s and %s are not two pictures of one size", tok[2],
                     tok[3]);
            } else {
                for (j = l1; j >= 3; j -= 3)
                    nd += memcmp(d1 + j - 3, d2 + j - 3, 3) != 0;
                if (nd > (n == 5 ? atol(tok[4]) : 0L)) {
                    ed_snprintf(msg, sizeof msg, "%ld pixels of %s", nd,
                                tok[2]);
                    fail("%s differ in %s", msg, tok[3]);
                }
            }
            ed_free(d1);
            ed_free(d2);
        } else if (strcmp(tok[1], "counts") == 0 && n == 5) {
            v[0] = ed_g_count(M.as, ED_GV);
            v[1] = ed_g_count(M.as, ED_GE);
            v[2] = ed_g_count(M.as, ED_GF);
            ed_snprintf(msg, sizeof msg, "%d %d %d", v[0], v[1], v[2]);
            if (v[0] != atoi(tok[2]) || v[1] != atoi(tok[3]) ||
                v[2] != atoi(tok[4]))
                fail("counts are v e f = %s%s", msg, "");
        } else if (strcmp(tok[1], "vcb") == 0) {
            p = rest + strlen("vcb");
            p += strspn(p, " \t");
            if (strcmp(C.vcb, p) != 0)
                fail("Measurements box is \"%s\", not \"%s\"", C.vcb, p);
        } else if (strcmp(tok[1], "tip") == 0) {
            p = rest + strlen("tip");
            p += strspn(p, " \t");
            for (i = 0; i < C.nov; i++)
                if (C.ov[i].kind == ED_OV_TEXT && C.ov[i].text != NULL &&
                    strcmp(C.ov[i].text, p) == 0)
                    break;
            if (i == C.nov)
                fail("no tooltip \"%s\"%s", p, "");
        } else if (strcmp(tok[1], "notip") == 0) {
            p = rest + strlen("notip");
            p += strspn(p, " \t");
            for (i = 0; i < C.nov; i++)
                if (C.ov[i].kind == ED_OV_TEXT && C.ov[i].text != NULL &&
                    strcmp(C.ov[i].text, p) == 0)
                    fail("tooltip \"%s\" is shown%s", p, "");
        } else if (strcmp(tok[1], "hint") == 0 && n == 3) {
            if (strcmp(hint_nm[C.hint], tok[2]) != 0)
                fail("hint is %s, not %s", hint_nm[C.hint], tok[2]);
        } else if (strcmp(tok[1], "valid") == 0) {
            if (invalid(msg, sizeof msg))
                fail("model not valid: %s%s", msg, "");
        } else if (strcmp(tok[1], "refused") == 0 && n == 3) {
            if (C.refused != atoi(tok[2]))
                fail("refused is %s, not %s", C.refused ? "1" : "0", tok[2]);
        } else if (strcmp(tok[1], "sel") == 0 && n == 3) {
            ed_snprintf(msg, sizeof msg, "%d", M.nsel);
            if (M.nsel != atoi(tok[2]))
                fail("selection is %s, not %s", msg, tok[2]);
        } else if (strcmp(tok[1], "groups") == 0 && n == 3) {
            k = ed_g_count(M.as, ED_GI);
            ed_snprintf(msg, sizeof msg, "%d", k);
            if (k != atoi(tok[2]))
                fail("groups are %s, not %s", msg, tok[2]);
        } else if (strcmp(tok[1], "dims") == 0 && n == 3) {
            k = ed_g_count(M.as, ED_GX);
            ed_snprintf(msg, sizeof msg, "%d", k);
            if (k != atoi(tok[2]))
                fail("dimensions are %s, not %s", msg, tok[2]);
        } else if (strcmp(tok[1], "sects") == 0 && (n == 3 || n == 4)) {
            /* the model's section planes; then how many are active */
            ed_plane pl;

            k = ed_g_count(&M.s, ED_GS);
            ed_snprintf(msg, sizeof msg, "%d", k);
            if (k != atoi(tok[2]))
                fail("section planes are %s, not %s", msg, tok[2]);
            if (n == 4 && ed_md_sect_plane(&M, &pl) != atoi(tok[3]))
                fail("the active section plane: not %s", tok[3], "");
        } else if (strcmp(tok[1], "oriented") == 0) {
            k = misoriented();
            ed_snprintf(msg, sizeof msg, "%d", k);
            if (k != 0)
                fail("%s edge(s) join faces that look opposite ways%s", msg,
                     "");
        } else if (strcmp(tok[1], "path") == 0) {
            p = rest + strlen("path");
            p += strspn(p, " \t");
            ed_md_path_text(&M, "Model", "Group", " > ", msg, sizeof msg);
            if (strcmp(msg, p) != 0)
                fail("path is \"%s\", not \"%s\"", msg, p);
        } else if (strcmp(tok[1], "box") == 0 && n == 4) {
            /* expect box X0,Y0,Z0 X1,Y1,Z1: the world box of it all */
            ed_v3 a, b, lo, hi;
            ed_m4 I;
            int any = 0;

            if (sscanf(tok[2], "%lf,%lf,%lf", &a.x, &a.y, &a.z) != 3 ||
                sscanf(tok[3], "%lf,%lf,%lf", &b.x, &b.y, &b.z) != 3)
                return 0;
            ed_m4_ident(&I);
            lo = hi = ed_v3_make(0.0, 0.0, 0.0);
            ed_set_mbox(&M.s, M.sets, M.nsets, &I, &lo, &hi, &any);
            if (!any || ed_v3_dist(lo, a) > 1e-6 ||
                ed_v3_dist(hi, b) > 1e-6) {
                sprintf(msg, "%g,%g,%g %g,%g,%g", lo.x, lo.y, lo.z, hi.x,
                        hi.y, hi.z);
                fail("box is %s%s", msg, "");
            }
        } else if (strcmp(tok[1], "vertex") == 0 && n == 3) {
            ed_v3 q;
            if (sscanf(tok[2], "%lf,%lf,%lf", &q.x, &q.y, &q.z) != 3)
                return 0;
            for (i = 1; i < ED_GN(M.as, ED_GV); i++)
                if (ed_g_alive(M.as, ED_GV, (ed_h)i) &&
                    ed_v3_dist(ED_GVP(M.as, i)->p, q) < 1e-6)
                    break;
            if (i >= ED_GN(M.as, ED_GV))
                fail("no vertex at %s%s", tok[2], "");
        } else if (strcmp(tok[1], "pixel") == 0 && (n == 4 || n == 5)) {
            /* expect pixel POS #RRGGBB [TOL]: the shot's color there */
            const unsigned char *px, *q;
            unsigned long want;
            int pw, ph, tol = n == 5 ? atoi(tok[4]) : 24, d, xx, yy, best;

            if (!pos(tok[2], &xx, &yy) || tok[3][0] != '#' ||
                sscanf(tok[3] + 1, "%lx", &want) != 1)
                return 0;
            shot(NULL);
            px = ed_sw_pixels(BE, &pw, &ph);
            if (xx < 1 || yy < 1 || xx >= pw - 1 || yy >= ph - 1)
                return 0;
            /* the best of the 3 x 3 pixels around: a point lands on a
               pixel only to within rounding */
            best = 999;
            for (k = -1; k <= 1; k++)
                for (i = -1; i <= 1; i++) {
                    q = px + 3 * ((long)(yy + k) * pw + xx + i);
                    d = abs(q[0] - (int)((want >> 16) & 0xFF));
                    if (abs(q[1] - (int)((want >> 8) & 0xFF)) > d)
                        d = abs(q[1] - (int)((want >> 8) & 0xFF));
                    if (abs(q[2] - (int)(want & 0xFF)) > d)
                        d = abs(q[2] - (int)(want & 0xFF));
                    if (d < best) {
                        best = d;
                        ed_snprintf(msg, sizeof msg, "#%02X%02X%02X", q[0],
                                    q[1], q[2]);
                    }
                }
            d = best;
            if (d > tol)
                fail("pixel is %s, not %s", msg, tok[3]);
        } else if (strcmp(tok[1], "inside") == 0 && n == 3) {
            /* expect inside 0|1: ed_gv_inside() for the view */
            ed_ms_build(&MS, &M, HIDDEN, C.hface);
            ed_cam_update(&CAM, W, H);
            if (ed_gv_inside(&CAM, &MS.allf) != (atoi(tok[2]) != 0))
                fail("the eye is %sin a solid%s",
                     atoi(tok[2]) != 0 ? "not " : "", "");
        } else if (strcmp(tok[1], "behind") == 0 && n == 3) {
            /* expect behind 0|1: points of the model are behind the
               eye (its near plane), in perspective */
            ed_ms_build(&MS, &M, HIDDEN, C.hface);
            ed_cam_update(&CAM, W, H);
            for (i = 0, k = 0; i < MS.mesh.nv && !CAM.ortho; i++)
                k |= ed_v3_dot(ed_v3_sub(MS.mesh.v[i], CAM.eye), CAM.fwd) <
                     CAM.near_d;
            if (k != (atoi(tok[2]) != 0))
                fail("%s point of the model is behind the eye%s",
                     k ? "a" : "no", "");
        } else if (strcmp(tok[1], "pruned") == 0 && n == 3) {
            /* expect pruned 0|1: the last quick frame left branches out */
            if ((ed_sw_pruned(BE) > 0) != (atoi(tok[2]) != 0)) {
                ed_snprintf(msg, sizeof msg, "%d", ed_sw_pruned(BE));
                fail("the quick frame left out %s branches%s", msg, "");
            }
        } else if (strcmp(tok[1], "stroke") == 0 && (n == 5 || n == 6)) {
            /* expect stroke POS POS #RRGGBB [TOL]: a line of that color
               from the one to the other, with no gap */
            const unsigned char *px, *q;
            unsigned long want;
            int pw, ph, tol = n == 6 ? atoi(tok[5]) : 24, d, xx, yy, best;
            int x1, y1, steps, j, flat, gaps = 0;

            if (!pos(tok[2], &xx, &yy) || !pos(tok[3], &x1, &y1) ||
                tok[4][0] != '#' || sscanf(tok[4] + 1, "%lx", &want) != 1)
                return 0;
            shot(NULL);
            px = ed_sw_pixels(BE, &pw, &ph);
            if (xx < 1 || yy < 1 || xx >= pw - 1 || yy >= ph - 1 || x1 < 1 ||
                y1 < 1 || x1 >= pw - 1 || y1 >= ph - 1)
                return 0;
            flat = abs(x1 - xx) >= abs(y1 - yy);
            steps = flat ? abs(x1 - xx) : abs(y1 - yy);
            /* a step along the longer side at a time: one of the three
               pixels across the line there */
            for (j = 0; j <= steps; j++) {
                i = steps > 0 ? xx + (int)floor((x1 - xx) * (double)j /
                                                steps + 0.5) : xx;
                k = steps > 0 ? yy + (int)floor((y1 - yy) * (double)j /
                                                steps + 0.5) : yy;
                best = 999;
                for (d = -1; d <= 1; d++) {
                    int c;

                    q = px + 3 * ((long)(k + (flat ? d : 0)) * pw + i +
                                  (flat ? 0 : d));
                    c = abs(q[0] - (int)((want >> 16) & 0xFF));
                    if (abs(q[1] - (int)((want >> 8) & 0xFF)) > c)
                        c = abs(q[1] - (int)((want >> 8) & 0xFF));
                    if (abs(q[2] - (int)(want & 0xFF)) > c)
                        c = abs(q[2] - (int)(want & 0xFF));
                    if (c < best)
                        best = c;
                }
                if (best > tol)
                    gaps++;
            }
            if (gaps > 0) {
                ed_snprintf(msg, sizeof msg, "%d of %d", gaps, steps + 1);
                fail("the line to %s has gaps: %s pixels", tok[3], msg);
            }
        } else if (strcmp(tok[1], "patch") == 0 && (n == 4 || n == 5)) {
            /* expect patch POS #RRGGBB [TOL]: all the 7 x 7 pixels */
            const unsigned char *px, *q;
            unsigned long want;
            int pw, ph, tol = n == 5 ? atoi(tok[4]) : 24, d, xx, yy, worst;

            if (!pos(tok[2], &xx, &yy) || tok[3][0] != '#' ||
                sscanf(tok[3] + 1, "%lx", &want) != 1)
                return 0;
            shot(NULL);
            px = ed_sw_pixels(BE, &pw, &ph);
            if (xx < 3 || yy < 3 || xx >= pw - 3 || yy >= ph - 3)
                return 0;
            worst = -1;
            for (k = -3; k <= 3; k++)
                for (i = -3; i <= 3; i++) {
                    q = px + 3 * ((long)(yy + k) * pw + xx + i);
                    d = abs(q[0] - (int)((want >> 16) & 0xFF));
                    if (abs(q[1] - (int)((want >> 8) & 0xFF)) > d)
                        d = abs(q[1] - (int)((want >> 8) & 0xFF));
                    if (abs(q[2] - (int)(want & 0xFF)) > d)
                        d = abs(q[2] - (int)(want & 0xFF));
                    if (d > worst) {
                        worst = d;
                        ed_snprintf(msg, sizeof msg, "#%02X%02X%02X", q[0],
                                    q[1], q[2]);
                    }
                }
            if (worst > tol)
                fail("a pixel of the patch is %s, not %s", msg, tok[3]);
        } else if (strcmp(tok[1], "profiles") == 0 && n == 3) {
            ed_ms_build(&MS, &M, HIDDEN, C.hface);
            ed_cam_update(&CAM, W, H);
            ed_ms_profile(&MS, &CAM);
            ed_ms_dims(&MS, &CAM);
            k = (MS.npo[0] + MS.npo[1] + MS.npo[2]) / 2;
            ed_snprintf(msg, sizeof msg, "%d", k);
            if (k != atoi(tok[2]))
                fail("profiles are %s, not %s", msg, tok[2]);
        } else if (strcmp(tok[1], "solid") == 0 && n == 3) {
            k = inspect(msg, sizeof msg);
            if (k != (strcmp(tok[2], "yes") == 0))
                fail("solid is %s (%s)", k ? "yes" : "no", msg);
        } else if (strcmp(tok[1], "issues") == 0) {
            p = rest + strlen("issues");
            p += strspn(p, " \t");
            inspect(msg, sizeof msg);
            if (strcmp(msg, p) != 0)
                fail("issues are \"%s\", not \"%s\"", msg, p);
        } else if (strcmp(tok[1], "info") == 0) {
            p = rest + strlen("info");
            p += strspn(p, " \t");
            ed_sb_init(&b);
            info(&b);
            if (strstr(b.s, p) == NULL)
                fail("Entity Info has no \"%s\":\n%s", p, b.s);
            ed_sb_free(&b);
        } else if (strcmp(tok[1], "row") == 0 && n >= 4) {
            /* expect row N TEXT: the Outliner's row N, without its
               indent, is TEXT; * before TEXT: and it is the current */
            ed_orow *rows;
            int nr, r = atoi(tok[2]);

            nr = ed_ol_build(&M, &rows);
            p = strstr(rest, tok[2]) + strlen(tok[2]);
            p += strspn(p, " \t");
            ed_sb_init(&b);
            if (r < 0 || r >= nr) {
                fail("no row %s%s", tok[2], "");
            } else {
                ed_ol_text(&M, &rows[r], "Model", "Group", &b);
                if (*p == '*' && ed_ol_current(&M, rows, nr) != r)
                    fail("row %s is not the current one%s", tok[2], "");
                if (*p == '*')
                    p++;
                if (strcmp(b.s + strspn(b.s, " "), p) != 0)
                    fail("row %s is \"%s\"", tok[2], b.s);
            }
            ed_sb_free(&b);
            ed_free(rows);
        } else {
            return 0;
        }
    } else {
        return 0;
    }
#undef IS
    return 1;
}

int main(int argc, char **argv)
{
    char line[512];
    FILE *f = stdin;
    int i, bad = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0) {
            QUIET = 1;
        } else if (f == stdin) {
            if ((f = fopen(argv[i], "r")) == NULL) {
                fprintf(stderr, "eddrive: can't open %s\n", argv[i]);
                return 2;
            }
        } else {
            fprintf(stderr, "usage: eddrive [-q] [script]\n");
            return 2;
        }
    }
    setup();
    while (fgets(line, sizeof line, f) != NULL) {
        LINE++;
        line[strcspn(line, "\r\n")] = '\0';
        if (!run(line)) {
            fprintf(stderr, "eddrive: line %d: bad command: %s\n", LINE,
                    line);
            bad = 1;
            break;
        }
    }
    if (f != stdin)
        fclose(f);
    cancel();
    ed_inf_free(&IC);
    ed_ms_free(&MS);
    ed_scn_free(&SCN);
    BE->close(BE);
    ed_md_free(&M);
    ed_md_free(&CLIP);
    if (bad)
        return 2;
    if (FAILS > 0)
        printf("%d expectation(s) failed\n", FAILS);
    return FAILS > 0 ? 1 : 0;
}
