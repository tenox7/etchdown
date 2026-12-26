/*
 * cmdtab.c - every command (ARCHITECTURE 8.1), and the menu layout.
 * Labels are resources (app.c), keyed by these names; what keys and
 * buttons run them is the key map's (cmd/bind.c, ui/keys.c).
 */
#include <stdio.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "view/nav.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "ui/toolbar.h"
#include "doc/solidop.h"

const char *const ed_menu_layout[] = {
    "file", "new", "open", "-", "save", "saveAs", "-", ">import",
    "importStl", "import3mf", "importObj", "<", ">export",
    "exportStl", "export3mf", "exportObj", "exportGltf", "<", "-", "quit",
    NULL,
    "edit", "undo", "redo", "-", "cut", "copy", "paste", "pasteInPlace",
    "erase", "-",
    "selectAll", "selectNone",
    "-", "makeGroup", "makeComponent", "explode", "makeUnique",
    "editGroup", "closeGroup", "-", "hide", "unhideAll", "-",
    ">intersectFaces", "intersectModel", "intersectSelection",
    "intersectContext", "<", "reverseFaces", "activeCut", "deleteGuides",
    "-", "preferences", NULL,
    "view", ">toolbars", "standard", "largeToolSet", "<",
    ">faceStyle", "xray", "backEdges", "-", "wireframe", "hiddenLine",
    "shaded", "monochrome", "-", "wireMoving",
    "slideMoving", "wireEditing", "<", "-",
    "axes", "ground", "hidden", "sectionPlanes", "sectionCuts",
    "printerBed", ">printer", "*printers",
    "<", "scaleFigure", NULL,
    "camera", "previous", "resetView", ">views", "iso", "top", "front",
    "right", "back", "left", "bottom", "<", "-", "parallel", "perspective",
    "-",
    "ndofFly", "-",
    "zoomWindow", "zoomExtents", "zoomIn", "zoomOut", NULL,
    "draw", "line", "rectangle", "circle", "polygon", "arcCenter", "arc",
    "arc3", NULL,
    "tools", "select", "eraser", "paintBucket", "-", "pushpull", "move",
    "rotate",
    "scale", "offset", "followMe", ">solidTools", "outerShell",
    "solidIntersect", "solidUnion", "solidSubtract", "solidTrim",
    "solidSplit", "<", "-", "tape", "protractor", "dimension",
    "sectionPlane", "text3d", "-",
    "orbit", "pan",
    "zoom", "-", "dropToBed", "centerOnBed", "printCheck", NULL,
    "window", "entityInfo", "materials", "outliner", "components",
    "tags",
    "solidCheck", NULL,
    "debug", ">scenes", "cube", "stairs", "stress", "-", "house",
    "village", "castle", "chess", "vase", "gears", "shuttle",
#ifdef ED_SGI_LOGO
    "sgiLogo",
#endif
    "<", "-", "spin", "fps", "lod", "-",
    "validate", "dump", "-", "graphicsInfo", NULL,
    "help", "about", NULL,
    NULL
};

/* the toolbars (UX_SPEC 2): across the top SketchUp's Standard, Camera,
   Views and Face Style bars in one row; the drawing tools are in the
   Large Tool Set at the left, by rows of two */
const char *const ed_tb_layout[] = {
    "new", "open", "save", "-", "cut", "copy", "paste", "erase", "-",
    "undo", "redo", "-", "orbit", "pan", "zoom", "zoomWindow",
    "zoomExtents", "previous", "-", "iso", "top", "front", "right",
    "back", "left", "-", "parallel", "perspective", "-", "xray",
    "wireframe", "hiddenLine", "shaded", "monochrome", NULL
};

const char *const ed_palette_layout[] = {
    "select", "makeGroup", "eraser", "paintBucket", "line", "arc",
    "arcCenter", "arc3", "rectangle",
    "circle", "polygon", "offset", "move", "pushpull", "rotate", "scale",
    "tape", "protractor", "dimension", "sectionPlane", "orbit", "pan",
    "zoom",
    "zoomWindow",
    "zoomExtents", "previous", NULL
};

/* the context menu (right button), UX_SPEC 3.3; ">name" a submenu to
   "<", as in the menu bar */
const char *const ed_ctx_layout[] = {
    "entityInfo", "-", "erase", ">intersectFaces", "intersectModel",
    "intersectSelection", "intersectContext", "<", "reverseFaces",
    "activeCut", "-", "makeGroup",
    "makeComponent", "explode", "makeUnique", "editGroup", "closeGroup",
    "hide", "-", "dropToBed", "centerOnBed",
    "-", "selectAll", "selectNone", "-", "deleteGuides", NULL
};

static const ed_tool *const tools[] = {
    &ed_tool_select, &ed_tool_line, &ed_tool_eraser, &ed_tool_orbit,
    &ed_tool_pan, &ed_tool_zoom, &ed_tool_rect, &ed_tool_circle,
    &ed_tool_polygon, &ed_tool_arc, &ed_tool_pushpull, &ed_tool_move,
    &ed_tool_rotate, &ed_tool_tape, &ed_tool_scale, &ed_tool_protractor,
    &ed_tool_offset, &ed_tool_follow, &ed_tool_shell, &ed_tool_intersect,
    &ed_tool_union, &ed_tool_subtract, &ed_tool_trim, &ed_tool_split,
    &ed_tool_bucket, &ed_tool_dim, &ed_tool_sect, &ed_tool_arcc,
    &ed_tool_arc3
};

#define APP(ctx) ((ed_app *)(ctx))

/* after a command: redraw, then its note (hint >= 0) on the status
   line, where it stays until the pointer moves; the other way round
   the tool's hint covers the note at once */
static void done(ed_app *a, int hint)
{
    ed_vp_changed(a->vp);
    if (hint >= 0)
        ed_app_hint(a, a->res.hints[hint]);
}

static void c_new(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_file_new(APP(ctx));
}

/* 0 open, 1 save, 2 save as, 3 export STL, 4 OBJ, 5 3MF, 6 import
   STL, 7 print check, 8 import 3MF, 9 import OBJ, 10 export glTF */
static void c_file(void *ctx, int what)
{
    ed_app *a = APP(ctx);

    switch (what) {
    case 0: ed_file_open(a); break;
    case 1: ed_file_save(a); break;
    case 2: ed_file_save_as(a); break;
    case 6: ed_file_import(a, 0); break;
    case 7: ed_file_print_check(a); break;
    case 8: ed_file_import(a, 2); break;
    case 9: ed_file_import(a, 1); break;
    case 10: ed_file_export(a, 3); break;
    default: ed_file_export(a, what - 3); break;
    }
}

/* 0 copy, 1 cut: the selection to the clipboard */
static void c_copy(void *ctx, int cut)
{
    ed_app *a = APP(ctx);
    int n;

    ed_vp_cancel(a->vp);
    ed_md_new(&a->clip);
    n = ed_md_clip(&a->model, &a->clip);
    a->nclip = n;
    done(a, cut && n > 0 && ed_md_cut(&a->model) != ED_G_OK ?
         ED_HINT_REFUSED : -1);
}

/* 0 paste (the Paste tool), 1 paste in place */
static void c_paste(void *ctx, int here)
{
    ed_vp_paste(APP(ctx)->vp, here);
}

static int e_paste(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return APP(ctx)->nclip > 0;
}

static void c_quit(void *ctx, int arg)
{
    ED_UNUSED(arg);
    if (ed_file_keep(APP(ctx)))
        APP(ctx)->quit = 1;
}

static void c_undo(void *ctx, int redo)
{
    ed_vp_undo(APP(ctx)->vp, redo);
}

static int e_undo(void *ctx, int redo)
{
    return ed_un_name(&APP(ctx)->model.un, redo) != NULL;
}

static void c_erase(void *ctx, int arg)
{
    ed_app *a = APP(ctx);

    ED_UNUSED(arg);
    ed_vp_cancel(a->vp);
    done(a, ed_md_erase_sel(&a->model) != ED_G_OK ? ED_HINT_REFUSED : -1);
}

static void c_reverse(void *ctx, int arg)
{
    ed_app *a = APP(ctx);

    ED_UNUSED(arg);
    ed_vp_cancel(a->vp);
    done(a, ed_md_reverse_sel(&a->model) != ED_G_OK ? ED_HINT_REFUSED : -1);
}

static int e_faces(void *ctx, int arg)
{
    ed_model *m = &APP(ctx)->model;
    int i;

    ED_UNUSED(arg);
    for (i = 1; i < ED_GN(m->as, ED_GF); i++)
        if (ed_md_sel(m, ED_SK_FACE, (ed_h)i))
            return 1;
    for (i = 1; i < ED_GN(m->as, ED_GS); i++)   /* section planes too */
        if (ed_md_sel(m, ED_SK_SECT, (ed_h)i))
            return 1;
    return 0;
}

/* Intersect Faces with ED_IX_* */
static void c_intersect(void *ctx, int with)
{
    ed_app *a = APP(ctx);
    int rc;

    ed_vp_cancel(a->vp);
    rc = ed_md_intersect(&a->model, with);
    done(a, rc == ED_G_SHORT ? ED_HINT_NOCUT : rc == ED_G_FAIL ?
         ED_HINT_REFUSED : -1);
}

static int e_intersect(void *ctx, int with)
{
    ED_UNUSED(with);
    return APP(ctx)->model.nsel > 0;
}

/* the one selected section plane, or 0 */
static ed_h one_sect(ed_model *m)
{
    ed_h x = 0;
    int i;

    if (m->as != &m->s)
        return 0;
    for (i = 1; i < ED_GN(&m->s, ED_GS); i++)
        if (ed_md_sel(m, ED_SK_SECT, (ed_h)i)) {
            if (x != 0)
                return 0;
            x = (ed_h)i;
        }
    return x;
}

/* Edit > Active Cut: the selected section plane cuts, or no more */
static void c_actcut(void *ctx, int arg)
{
    ed_app *a = APP(ctx);
    ed_h x = one_sect(&a->model);

    ED_UNUSED(arg);
    if (x == 0)
        return;
    ed_vp_cancel(a->vp);
    done(a, ed_md_sect_active(&a->model, x,
                              !(ED_GSP(&a->model.s, x)->fl & ED_S_ACTIVE))
            != ED_G_OK ? ED_HINT_REFUSED : -1);
}

static int e_actcut(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return one_sect(&APP(ctx)->model) != 0;
}

static int k_actcut(void *ctx, int arg)
{
    ed_model *m = &APP(ctx)->model;
    ed_h x = one_sect(m);

    ED_UNUSED(arg);
    return x != 0 && (ED_GSP(&m->s, x)->fl & ED_S_ACTIVE) != 0;
}

static void c_delguides(void *ctx, int arg)
{
    ed_app *a = APP(ctx);

    ED_UNUSED(arg);
    ed_vp_cancel(a->vp);
    done(a, ed_md_del_guides(&a->model) != ED_G_OK ? ED_HINT_REFUSED : -1);
}

static int e_guides(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return APP(ctx)->model.as->p[ED_GG].live > 0;
}

static int e_sel(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return APP(ctx)->model.nsel > 0;
}

static void c_select(void *ctx, int all)
{
    ed_app *a = APP(ctx);

    if (all)
        ed_md_sel_all(&a->model);
    else
        ed_md_sel_clear(&a->model);
    ed_vp_changed(a->vp);
}

static int vstate(ed_app *a, int vc)
{
    switch (vc) {
    case ED_VC_AXES:   return ed_vp_state(a->vp, ED_VS_AXES);
    case ED_VC_GROUND: return ed_vp_state(a->vp, ED_VS_GROUND);
    case ED_VC_BED:    return ed_vp_state(a->vp, ED_VS_BED);
    case ED_VC_FIGURE: return ed_vp_state(a->vp, ED_VS_FIGURE);
    case ED_VC_SPIN:   return ed_vp_state(a->vp, ED_VS_SPIN);
    case ED_VC_FPS:    return ed_vp_state(a->vp, ED_VS_FPS);
    case ED_VC_LOD:    return ed_vp_state(a->vp, ED_VS_LOD);
    case ED_VC_HIDDEN: return a->show_hidden;
    case ED_VC_SECTS:  return !a->no_sects;
    case ED_VC_CUTS:   return !a->no_cuts;
    case ED_VC_XRAY:   return a->xray;
    case ED_VC_BACKEDGES: return a->backedges;
    case ED_VC_NAVWIRE: return a->nav_wire;
    case ED_VC_EDITWIRE: return a->edit_wire;
    case ED_VC_NAVSLIDE: return a->nav_slide;
    }
    return 0;
}

/* on/off items: flip */
static void c_flip(void *ctx, int vc)
{
    ed_vp_command(APP(ctx)->vp, vc, !vstate(APP(ctx), vc));
}

static int k_flip(void *ctx, int vc)
{
    return vstate(APP(ctx), vc);
}

static void c_cam(void *ctx, int vc)
{
    ed_vp_command(APP(ctx)->vp, vc, 0);
}

static void c_std(void *ctx, int view)
{
    ed_vp_command(APP(ctx)->vp, ED_VC_VIEW, view);
}

static void c_ortho(void *ctx, int on)
{
    ed_vp_command(APP(ctx)->vp, ED_VC_ORTHO, on);
}

static int k_ortho(void *ctx, int on)
{
    return ed_vp_state(APP(ctx)->vp, ED_VS_ORTHO) == on;
}

static void c_tool(void *ctx, int t)
{
    ed_vp_tool(APP(ctx)->vp, tools[t]);
}

static int k_tool(void *ctx, int t)
{
    return APP(ctx)->tool == tools[t];
}

static void c_scene(void *ctx, int i)
{
    if (!ed_file_keep(APP(ctx)))
        return;
    ed_vp_command(APP(ctx)->vp, ED_VC_SCENE, i);
    ed_file_untitled(APP(ctx));
}

static void c_validate(void *ctx, int arg)
{
    ed_app *a = APP(ctx);
    char msg[200], buf[300];

    ED_UNUSED(arg);
    if (ed_g_validate(&a->model.s, msg, sizeof msg))
        ed_snprintf(buf, sizeof buf, "%s: %s", a->res.model_bad, msg);
    else
        ed_snprintf(buf, sizeof buf, "%s: %d %s, %d edges, %d faces",
                    a->res.model_ok, ed_g_count(&a->model.s, ED_GV),
                    "vertices", ed_g_count(&a->model.s, ED_GE),
                    ed_g_count(&a->model.s, ED_GF));
    ed_app_hint(a, buf);
}

/* the canonical dump on standard output, for debugging */
static void c_dump(void *ctx, int arg)
{
    ed_sbuf b;

    ED_UNUSED(arg);
    ed_sb_init(&b);
    ed_g_dump(&APP(ctx)->model.s, &b);
    fputs(b.s, stdout);
    fflush(stdout);
    ed_sb_free(&b);
}

/* the one selected group, or 0 */
static ed_h one_group(ed_app *a)
{
    ed_model *m = &a->model;
    ed_h h = 0;
    int i;

    if (m->nsel != 1)
        return 0;
    for (i = 1; i < ED_GN(m->as, ED_GI); i++)
        if (ed_md_sel(m, ED_SK_INST, (ed_h)i))
            h = (ed_h)i;
    return h;
}

static void c_group(void *ctx, int what)
{
    ed_app *a = APP(ctx);
    ed_gopt o;
    ed_h g;
    int rc = ED_G_OK;

    ed_vp_cancel(a->vp);
    switch (what) {
    case 0:
        rc = ed_md_group(&a->model);
        break;
    case 1:
        o.has_eye = 0;
        if ((g = one_group(a)) != 0)
            rc = ed_md_explode(&a->model, g, &o);
        break;
    case 2:
        if ((g = one_group(a)) != 0)
            ed_md_enter(&a->model, g);
        break;
    case 4:
        rc = ed_md_component(&a->model, NULL);
        break;
    case 5:
        rc = ed_md_unique(&a->model);
        break;
    case 6:
    case 7:
        rc = ed_md_hide(&a->model, what == 6);
        break;
    default:
        ed_md_leave(&a->model);
        break;
    }
    done(a, rc == ED_G_FAIL ? ED_HINT_REFUSED : -1);
}

static int e_group(void *ctx, int what)
{
    ed_app *a = APP(ctx);

    ed_model *m = &a->model;
    int i;

    switch (what) {
    case 0:
    case 4:
        return m->nsel > 0;
    case 1:
    case 2:
        return one_group(a) != 0;
    case 5:
        for (i = 1; i < ED_GN(m->as, ED_GI); i++)
            if (ed_md_sel(m, ED_SK_INST, (ed_h)i) &&
                ed_md_is_comp(m, (int)ED_GIP(m->as, i)->def))
                return 1;
        return 0;
    case 6:
        for (i = 1; i < ED_GN(m->as, ED_GI); i++)
            if (ed_md_sel(m, ED_SK_INST, (ed_h)i))
                return 1;
        return 0;
    case 7:
        for (i = 1; i < ED_GN(m->as, ED_GI); i++)
            if (ed_g_alive(m->as, ED_GI, (ed_h)i) &&
                (ED_GIP(m->as, i)->fl & ED_I_HIDDEN))
                return 1;
        return 0;
    }
    return m->npath > 0;
}

static void c_text3d(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_text3d(APP(ctx));
}

static void c_tags(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_tags(APP(ctx));
}

static int k_tags(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return ed_tags_shown(APP(ctx));
}

static void c_mats(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_materials(APP(ctx));
}

static int k_mats(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return ed_materials_shown(APP(ctx));
}

static void c_info(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_entity_info(APP(ctx));
}

static int k_info(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return ed_info_shown(APP(ctx));
}

static void c_inspect(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_inspector(APP(ctx));
}

static int k_inspect(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return ed_inspector_shown(APP(ctx));
}

static void c_comps(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_components(APP(ctx));
}

static int k_comps(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return ed_components_shown(APP(ctx));
}

static void c_outline(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_outliner(APP(ctx));
}

static int k_outline(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return ed_outliner_shown(APP(ctx));
}

/* 0 Drop to Bed, 1 Center on Bed */
static void c_bed(void *ctx, int center)
{
    ed_vp_bed(APP(ctx)->vp, center);
}

/* the model has something to move */
static int e_model(void *ctx, int arg)
{
    ed_eset *s = APP(ctx)->model.as;
    int i;

    ED_UNUSED(arg);
    for (i = 1; i < ED_GN(s, ED_GV); i++)
        if (ed_g_alive(s, ED_GV, (ed_h)i))
            return 1;
    for (i = 1; i < ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, (ed_h)i))
            return 1;
    return 0;
}

/* there is a bed to show (EtchDown*printerBed) */
static int e_bed(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return APP(ctx)->bed.x > 0.0;
}

/* Debug > Graphics Info: the display, the visual, the 3D library */
static void c_gfxinfo(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_gfx_info(APP(ctx));
}

static void c_about(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_about(APP(ctx));
}

static void c_style(void *ctx, int style)
{
    ed_vp_command(APP(ctx)->vp, ED_VC_STYLE, style);
}

static int k_style(void *ctx, int style)
{
    return APP(ctx)->face_style == style;
}

static void c_tbar(void *ctx, int which)
{
    ed_app *a = APP(ctx);

    ed_toolbar_show(a, which, !ed_toolbar_shown(a, which));
}

static int k_tbar(void *ctx, int which)
{
    return ed_toolbar_shown(APP(ctx), which);
}

#define PUSH ED_CMD_PUSH
#define TOGG ED_CMD_TOGGLE
#define RADI ED_CMD_RADIO

/* Camera > 3D Mouse Flies the Camera: else it moves the model */
static void c_ndoffly(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_m3d_fly(APP(ctx), !APP(ctx)->m3d.fly);
}

static int k_ndoffly(void *ctx, int arg)
{
    ED_UNUSED(arg);
    return APP(ctx)->m3d.fly;
}

/* not in the menus: for keys and 3D mouse buttons */
static void c_escape(void *ctx, int arg)
{
    ED_UNUSED(arg);
    if (APP(ctx)->vp != NULL)
        ed_vp_escape(APP(ctx)->vp);
}

static void c_m3d(void *ctx, int what)
{
    ed_m3d_do(APP(ctx), what);
}

static void c_projection(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_vp_command(APP(ctx)->vp, ED_VC_ORTHO,
                  !ed_vp_state(APP(ctx)->vp, ED_VS_ORTHO));
}

/* Edit > Preferences: the 3D mouse */
static void c_prefs(void *ctx, int arg)
{
    ED_UNUSED(arg);
    ed_prefs_show(APP(ctx));
}

static const ed_cmd table[] = {
    { "preferences", PUSH, 0, c_prefs, NULL, NULL },
    { "ndofFly", TOGG, 0, c_ndoffly, NULL, k_ndoffly },
    { "new", PUSH, 0, c_new, NULL, NULL },
    { "open", PUSH, 0, c_file, NULL, NULL },
    { "save", PUSH, 1, c_file, NULL, NULL },
    { "saveAs", PUSH, 2, c_file, NULL, NULL },
    { "exportStl", PUSH, 3, c_file, NULL, NULL },
    { "exportObj", PUSH, 4, c_file, NULL, NULL },
    { "export3mf", PUSH, 5, c_file, NULL, NULL },
    { "exportGltf", PUSH, 10, c_file, NULL, NULL },
    { "importStl", PUSH, 6, c_file, NULL, NULL },
    { "printCheck", PUSH, 7, c_file, NULL, NULL },
    { "import3mf", PUSH, 8, c_file, NULL, NULL },
    { "importObj", PUSH, 9, c_file, NULL, NULL },
    { "quit", PUSH, 0, c_quit, NULL, NULL },
    { "cut", PUSH, 1, c_copy, e_sel, NULL },
    { "copy", PUSH, 0, c_copy, e_sel, NULL },
    { "paste", PUSH, 0, c_paste, e_paste, NULL },
    { "pasteInPlace", PUSH, 1, c_paste, e_paste, NULL },
    { "undo", PUSH, 0, c_undo, e_undo, NULL },
    { "redo", PUSH, 1, c_undo, e_undo, NULL },
    { "erase", PUSH, 0, c_erase, e_sel, NULL },
    { "reverseFaces", PUSH, 0, c_reverse, e_faces, NULL },
    { "activeCut", TOGG, 0, c_actcut, e_actcut, k_actcut },
    { "deleteGuides", PUSH, 0, c_delguides, e_guides, NULL },
    { "selectAll", PUSH, 1, c_select, NULL, NULL },
    { "selectNone", PUSH, 0, c_select, e_sel, NULL },
    { "makeGroup", PUSH, 0, c_group, e_group, NULL },
    { "explode", PUSH, 1, c_group, e_group, NULL },
    { "makeComponent", PUSH, 4, c_group, e_group, NULL },
    { "makeUnique", PUSH, 5, c_group, e_group, NULL },
    { "hide", PUSH, 6, c_group, e_group, NULL },
    { "unhideAll", PUSH, 7, c_group, e_group, NULL },
    { "tags", TOGG, 0, c_tags, NULL, k_tags },
    { "materials", TOGG, 0, c_mats, NULL, k_mats },
    { "editGroup", PUSH, 2, c_group, e_group, NULL },
    { "closeGroup", PUSH, 3, c_group, e_group, NULL },
    { "standard", TOGG, ED_TB_TOP, c_tbar, NULL, k_tbar },
    { "largeToolSet", TOGG, ED_TB_PALETTE, c_tbar, NULL, k_tbar },
    { "wireframe", RADI, ED_STYLE_WIRE, c_style, NULL, k_style },
    { "hiddenLine", RADI, ED_STYLE_HIDDEN, c_style, NULL, k_style },
    { "shaded", RADI, ED_STYLE_SHADED, c_style, NULL, k_style },
    { "monochrome", RADI, ED_STYLE_MONO, c_style, NULL, k_style },
    { "xray", TOGG, ED_VC_XRAY, c_flip, NULL, k_flip },
    { "backEdges", TOGG, ED_VC_BACKEDGES, c_flip, NULL, k_flip },
    { "wireMoving", TOGG, ED_VC_NAVWIRE, c_flip, NULL, k_flip },
    { "slideMoving", TOGG, ED_VC_NAVSLIDE, c_flip, NULL, k_flip },
    { "wireEditing", TOGG, ED_VC_EDITWIRE, c_flip, NULL, k_flip },
    { "axes", TOGG, ED_VC_AXES, c_flip, NULL, k_flip },
    { "ground", TOGG, ED_VC_GROUND, c_flip, NULL, k_flip },
    { "printerBed", TOGG, ED_VC_BED, c_flip, e_bed, k_flip },
    { "scaleFigure", TOGG, ED_VC_FIGURE, c_flip, NULL, k_flip },
    { "dropToBed", PUSH, 0, c_bed, e_model, NULL },
    { "centerOnBed", PUSH, 1, c_bed, e_model, NULL },
    { "hidden", TOGG, ED_VC_HIDDEN, c_flip, NULL, k_flip },
    { "sectionPlanes", TOGG, ED_VC_SECTS, c_flip, NULL, k_flip },
    { "sectionCuts", TOGG, ED_VC_CUTS, c_flip, NULL, k_flip },
    { "previous", PUSH, ED_VC_PREVIOUS, c_cam, NULL, NULL },
    { "resetView", PUSH, ED_VC_RESET, c_cam, NULL, NULL },
    { "iso", PUSH, ED_VIEW_ISO, c_std, NULL, NULL },
    { "top", PUSH, ED_VIEW_TOP, c_std, NULL, NULL },
    { "front", PUSH, ED_VIEW_FRONT, c_std, NULL, NULL },
    { "right", PUSH, ED_VIEW_RIGHT, c_std, NULL, NULL },
    { "back", PUSH, ED_VIEW_BACK, c_std, NULL, NULL },
    { "left", PUSH, ED_VIEW_LEFT, c_std, NULL, NULL },
    { "bottom", PUSH, ED_VIEW_BOTTOM, c_std, NULL, NULL },
    { "parallel", RADI, 1, c_ortho, NULL, k_ortho },
    { "perspective", RADI, 0, c_ortho, NULL, k_ortho },
    { "zoomWindow", PUSH, ED_VC_ZWINDOW, c_cam, NULL, NULL },
    { "zoomExtents", PUSH, ED_VC_EXTENTS, c_cam, NULL, NULL },
    { "zoomIn", PUSH, ED_VC_ZIN, c_cam, NULL, NULL },
    { "zoomOut", PUSH, ED_VC_ZOUT, c_cam, NULL, NULL },
    { "select", RADI, 0, c_tool, NULL, k_tool },
    { "line", RADI, 1, c_tool, NULL, k_tool },
    { "eraser", RADI, 2, c_tool, NULL, k_tool },
    { "orbit", RADI, 3, c_tool, NULL, k_tool },
    { "pan", RADI, 4, c_tool, NULL, k_tool },
    { "zoom", RADI, 5, c_tool, NULL, k_tool },
    { "rectangle", RADI, 6, c_tool, NULL, k_tool },
    { "circle", RADI, 7, c_tool, NULL, k_tool },
    { "polygon", RADI, 8, c_tool, NULL, k_tool },
    { "arc", RADI, 9, c_tool, NULL, k_tool },
    { "arcCenter", RADI, 27, c_tool, NULL, k_tool },
    { "arc3", RADI, 28, c_tool, NULL, k_tool },
    { "pushpull", RADI, 10, c_tool, NULL, k_tool },
    { "move", RADI, 11, c_tool, NULL, k_tool },
    { "rotate", RADI, 12, c_tool, NULL, k_tool },
    { "tape", RADI, 13, c_tool, NULL, k_tool },
    { "scale", RADI, 14, c_tool, NULL, k_tool },
    { "protractor", RADI, 15, c_tool, NULL, k_tool },
    { "dimension", RADI, 25, c_tool, NULL, k_tool },
    { "sectionPlane", RADI, 26, c_tool, NULL, k_tool },
    { "text3d", PUSH, 0, c_text3d, NULL, NULL },
    { "offset", RADI, 16, c_tool, NULL, k_tool },
    { "followMe", RADI, 17, c_tool, NULL, k_tool },
    { "outerShell", RADI, 18, c_tool, NULL, k_tool },
    { "solidIntersect", RADI, 19, c_tool, NULL, k_tool },
    { "solidUnion", RADI, 20, c_tool, NULL, k_tool },
    { "solidSubtract", RADI, 21, c_tool, NULL, k_tool },
    { "solidTrim", RADI, 22, c_tool, NULL, k_tool },
    { "solidSplit", RADI, 23, c_tool, NULL, k_tool },
    { "paintBucket", RADI, 24, c_tool, NULL, k_tool },
    { "intersectModel", PUSH, ED_IX_MODEL, c_intersect, e_intersect,
      NULL },
    { "intersectSelection", PUSH, ED_IX_SEL, c_intersect, e_intersect,
      NULL },
    { "intersectContext", PUSH, ED_IX_CTX, c_intersect, e_intersect,
      NULL },
    { "cube", PUSH, 0, c_scene, NULL, NULL },
    { "stairs", PUSH, 1, c_scene, NULL, NULL },
    { "stress", PUSH, 2, c_scene, NULL, NULL },
    { "house", PUSH, 3, c_scene, NULL, NULL },
    { "village", PUSH, 4, c_scene, NULL, NULL },
    { "castle", PUSH, 5, c_scene, NULL, NULL },
    { "chess", PUSH, 6, c_scene, NULL, NULL },
    { "vase", PUSH, 7, c_scene, NULL, NULL },
    { "gears", PUSH, 8, c_scene, NULL, NULL },
    { "shuttle", PUSH, 9, c_scene, NULL, NULL },
#ifdef ED_SGI_LOGO
    { "sgiLogo", PUSH, 10, c_scene, NULL, NULL },
#endif
    { "spin", TOGG, ED_VC_SPIN, c_flip, NULL, k_flip },
    { "fps", TOGG, ED_VC_FPS, c_flip, NULL, k_flip },
    { "lod", TOGG, ED_VC_LOD, c_flip, NULL, k_flip },
    { "validate", PUSH, 0, c_validate, NULL, NULL },
    { "dump", PUSH, 0, c_dump, NULL, NULL },
    { "graphicsInfo", PUSH, 0, c_gfxinfo, NULL, NULL },
    { "entityInfo", TOGG, 0, c_info, NULL, k_info },
    { "solidCheck", TOGG, 0, c_inspect, NULL, k_inspect },
    { "components", TOGG, 0, c_comps, NULL, k_comps },
    { "outliner", TOGG, 0, c_outline, NULL, k_outline },
    { "about", PUSH, 0, c_about, NULL, NULL },
    /* in no menu: keys and buttons can have them (cmd/bind.c) */
    { "escape", PUSH, 0, c_escape, NULL, NULL },
    { "toggleProjection", PUSH, 0, c_projection, NULL, NULL },
    { "ndofRotate", PUSH, ED_M3_ROTATE, c_m3d, NULL, NULL },
    { "ndofPanZoom", PUSH, ED_M3_PANZOOM, c_m3d, NULL, NULL },
    { "ndofDominant", PUSH, ED_M3_DOMINANT, c_m3d, NULL, NULL },
    { "ndofFaster", PUSH, ED_M3_FASTER, c_m3d, NULL, NULL },
    { "ndofSlower", PUSH, ED_M3_SLOWER, c_m3d, NULL, NULL }
};

void ed_cmds_init(ed_app *a)
{
    ed_cmd_register(table, (int)ED_COUNT(table), a);
}
