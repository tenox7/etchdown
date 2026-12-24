/* tool.c - helpers shared by the tools, and the navigation tools. */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "tool/tool.h"
#include "view/pick.h"

void ed_tl_setup(ed_tctx *c, ed_camera *cam, ed_camera *lcam, int w, int h)
{
    ed_plane pl;

    ed_cam_update(cam, w, h);
    c->cam = cam;
    if (c->m->npath > 0) {
        /* inside a group the tools work in its own space */
        *lcam = *cam;
        ed_cam_local(lcam, &c->m->axf);
        c->cam = lcam;
    }
    c->ic->sets = c->m->sets;
    c->ic->nsets = c->m->nsets;
    /* what the active section plane cuts away is not picked */
    if (!c->nocut && ed_md_sect_plane(c->m, &pl))
        ed_pick_cut(&pl, c->m->npath > 0 ? &c->m->axf : NULL);
    else
        ed_pick_cut(NULL, NULL);
    c->gopt.eye = c->cam->eye;
    c->gopt.has_eye = 1;
}

/* the protractor: a circle with ticks every 15 degrees */
#define PROT_PX 40.0            /* protractor radius, pixels */

void ed_tl_protractor(ed_tctx *c, ed_v3 at, ed_v3 n)
{
    ed_v3 u, v, a, b;
    double x0, y0, x1, y1, r = 1.0, t;
    int i;

    ed_tl_axes(n, &u, &v);
    if (ed_cam_project(c->cam, at, &x0, &y0) &&
        ed_cam_project(c->cam, ed_v3_add(at, u), &x1, &y1) &&
        hypot(x1 - x0, y1 - y0) > 1e-9)
        r = PROT_PX / hypot(x1 - x0, y1 - y0);
    for (i = 0; i < 24; i++) {
        t = 2.0 * ED_PI * i / 24;
        a = ed_v3_add(at, ed_v3_add(ed_v3_scale(u, r * cos(t)),
                                    ed_v3_scale(v, r * sin(t))));
        t = 2.0 * ED_PI * (i + 1) / 24;
        b = ed_v3_add(at, ed_v3_add(ed_v3_scale(u, r * cos(t)),
                                    ed_v3_scale(v, r * sin(t))));
        ed_tl_line3(c, a, b, ED_COL_BLUE, 1);
        t = 2.0 * ED_PI * i / 24;
        b = ed_v3_add(at, ed_v3_add(ed_v3_scale(u, 0.85 * r * cos(t)),
                                    ed_v3_scale(v, 0.85 * r * sin(t))));
        ed_tl_line3(c, a, b, ED_COL_BLUE, 1);
    }
}

void ed_tl_clear(ed_tctx *c)
{
    c->nov = 0;
}

ed_oitem *ed_tl_item(ed_tctx *c, int kind)
{
    ed_oitem *o;

    if (c->nov >= ED_TOOL_OV)
        return NULL;
    o = &c->ov[c->nov++];
    memset(o, 0, sizeof *o);
    o->kind = kind;
    return o;
}

void ed_tl_line3(ed_tctx *c, ed_v3 a, ed_v3 b, int color, int width)
{
    double s[4];
    ed_oitem *o;

    if (!ed_cam_segment(c->cam, a, b, s) ||
        (o = ed_tl_item(c, ED_OV_LINE)) == NULL)
        return;
    o->x0 = (int)floor(s[0] + 0.5);
    o->y0 = (int)floor(s[1] + 0.5);
    o->x1 = (int)floor(s[2] + 0.5);
    o->y1 = (int)floor(s[3] + 0.5);
    o->color = color;
    o->dash = ED_DASH_SOLID;
    o->width = width;
}

void ed_tl_length(ed_tctx *c, double mm)
{
    ed_vcb_fmt(mm, c->m->units, c->m->prec, c->vcb, (int)sizeof c->vcb);
}

void ed_tl_dims(ed_tctx *c, double a, double b)
{
    char x[32], y[32];

    ed_vcb_fmt(a, c->m->units, c->m->prec, x, (int)sizeof x);
    ed_vcb_fmt(b, c->m->units, c->m->prec, y, (int)sizeof y);
    ed_snprintf(c->vcb, sizeof c->vcb, "%s, %s", x, y);
}

void ed_tl_glyph(ed_tctx *c, ed_v3 p, int shape, int color)
{
    double x, y;
    ed_oitem *o;

    if (!ed_cam_project(c->cam, p, &x, &y) ||
        (o = ed_tl_item(c, ED_OV_GLYPH)) == NULL)
        return;
    o->x0 = (int)floor(x + 0.5);
    o->y0 = (int)floor(y + 0.5);
    o->shape = shape;
    o->color = color;
}

void ed_tl_text(ed_tctx *c, int x, int y, const char *text)
{
    ed_oitem *o;

    if (text == NULL || text[0] == '\0' ||
        (o = ed_tl_item(c, ED_OV_TEXT)) == NULL)
        return;
    o->x0 = x;
    o->y0 = y;
    o->text = text;
}

#define LEVEL 0.1               /* |fwd.z| below this: a nearly level view */

ed_plane ed_tl_plane(ed_tctx *c, double sx, double sy, ed_v3 p, int axis)
{
    ed_hit h;
    ed_v3 f = c->cam->fwd;

    if (axis < 0 && ed_pick_face(c->cam, c->m->as, sx, sy, &h) &&
        fabs(ed_plane_dist(&ED_GFP(c->m->as, h.h)->pl, p)) < c->m->as->tol)
        return ED_GFP(c->m->as, h.h)->pl;
    if (axis < 0) {
        axis = 2;
        if (fabs(f.z) < LEVEL)
            axis = fabs(f.x) > fabs(f.y) ? 0 : 1;
    }
    return ed_plane_make(p, ed_v3_make(axis == 0, axis == 1, axis == 2));
}

void ed_tl_axes(ed_v3 n, ed_v3 *u, ed_v3 *v)
{
    const double a = 1.0 - 1e-9;

    if (fabs(n.z) > a) {
        *u = ed_v3_make(1.0, 0.0, 0.0);
        *v = ed_v3_make(0.0, 1.0, 0.0);
    } else if (fabs(n.x) > a) {
        *u = ed_v3_make(0.0, 1.0, 0.0);
        *v = ed_v3_make(0.0, 0.0, 1.0);
    } else if (fabs(n.y) > a) {
        *u = ed_v3_make(1.0, 0.0, 0.0);
        *v = ed_v3_make(0.0, 0.0, 1.0);
    } else {
        *u = ed_v3_norm(ed_v3_cross(ed_v3_make(0.0, 0.0, 1.0), n));
        *v = ed_v3_cross(n, *u);
    }
}

/* ---- navigation tools: the viewport does the work ------------------ */

static void nav_orbit(ed_tctx *c)
{
    c->hint = ED_HINT_ORBIT;
    c->label = ED_VL_NONE;
}

static void nav_pan(ed_tctx *c)
{
    c->hint = ED_HINT_PAN;
    c->label = ED_VL_NONE;
}

static void nav_zoom(ed_tctx *c)
{
    c->hint = ED_HINT_ZOOM;
    c->label = ED_VL_NONE;
}

static void nop_event(ed_tctx *c, const ed_tev *e)
{
    ED_UNUSED(c);
    ED_UNUSED(e);
}

static int nop_vcb(ed_tctx *c, const ed_vcb *v)
{
    ED_UNUSED(c);
    ED_UNUSED(v);
    return 0;
}

static void nop_key(ed_tctx *c, int k)
{
    ED_UNUSED(c);
    ED_UNUSED(k);
}

static void nop(ed_tctx *c)
{
    ed_tl_clear(c);
}

const ed_tool ed_tool_orbit = {
    "orbit", ED_TN_ORBIT, nav_orbit, nop_event, nop_vcb, nop_key, nop, nop
};
const ed_tool ed_tool_pan = {
    "pan", ED_TN_PAN, nav_pan, nop_event, nop_vcb, nop_key, nop, nop
};
const ed_tool ed_tool_zoom = {
    "zoom", ED_TN_ZOOM, nav_zoom, nop_event, nop_vcb, nop_key, nop, nop
};
