/*
 * viewport.c - the 3D view: the model, mouse and menu navigation
 * (UX_SPEC 3), the active tool, and the redraw policy (ARCHITECTURE 7.4).
 *
 * The viewport is a plain child window of the XmDrawingArea, created with
 * the visual and colormap chosen in visual.c (image planes on HP boards
 * whose default visual is an overlay).  app.c routes its events here.
 *
 * Buttons: the orbit button (middle) always navigates, as does Alt+left;
 * the left button goes to the active tool (or navigates, for the Orbit,
 * Pan and Zoom tools).  The tool also sees every pointer motion, for
 * inference.
 *
 * Redraw policy:
 * - While the camera moves (drag, wheel, animation) frames use the
 *   navigation LOD level whose last frame took under LOD_BUDGET ms.
 * - When it stops, a full-quality frame is drawn from an Xt work proc,
 *   i.e. only when no events wait.  It is interruptible: new input
 *   abandons it, and it runs again at the next idle moment.
 * - Tool feedback (glyphs, rubber bands, tooltips) is overlays: the
 *   pointer moves without a model redraw.  A model or selection change
 *   redraws the model layer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <X11/cursorfont.h>
#include <Xm/Xm.h>
#include "port/ed_port.h"
#include "view/camera.h"
#include "view/nav.h"
#include "view/pick.h"
#include "render/backend.h"
#include "render/scene.h"
#include "render/msnap.h"
#include "render/testscn.h"
#include "render/xcolor.h"
#include "render/r_xwire.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "ui/visual.h"

#define ORBIT_RATE 0.008        /* radians per pixel dragged */
#define ZOOM_RATE  0.01         /* Ctrl+drag: e-fold per 100 pixels */
#define WHEEL_STEP 0.8          /* one wheel click */
#define KEY_STEP   0.7          /* PageUp / PageDown */
#define SPIN_RATE  0.5          /* radians per second */
#define TICK_MS    10
#define ANIM_MS    400.0        /* menu camera moves (UX_SPEC 3.2) */
#define ANIM_SLOW  100.0        /* frames slower than this: jump instead */
#define LOD_BUDGET 80.0         /* ms per navigation frame */
#define LOD_QUICK  (-1)         /* a quick frame (ed_backend.quick) */
#define QUICK_FROM 25.0         /* ... where a whole one takes longer */
#define QUICK_WAIT 20           /* ... where one was not possible: frames
                                   until the next try */
#define QUICK_RETRY 60.0        /* ... where they were too slow: this
                                   many times their cost in budgets */
#define LOD_RETRY  15.0         /* a level that was too slow is tried again:
                                   1/15 of the time goes into that */
#define APERTURE   5.0          /* pick radius, pixels */
#define HIST_MAX   16
#define HIST_GAP   1000.0       /* wheel clicks closer than this: one step */
#define EMPTY_DIST 400.0        /* camera distance for an empty model */
#define NCUR       8            /* tool cursors */
#define MARKS      64           /* guide point markers drawn */

enum { NAV_NONE, NAV_ORBIT, NAV_PAN, NAV_ZOOM, NAV_ZWIN };

struct ed_viewport {
    ed_app       *app;
    Window        win;
    int           w, h;
    ed_xpal       pal;
    ed_backend   *be;
    ed_camera     cam;

    ed_msnap      ms;           /* the model, drawable */
    int           dirty;        /* ms must be rebuilt */
    int           late;         /* ms is right, the picture is not */
    ed_msnap      was;          /* ... the one before, to compare */

    /* The frame on the screen, if it is a whole one with faces (seen):
       when only the model changed since, only chg is drawn again. */
    int           seen;
    ed_camera     scam;
    ed_style      sstyle;
    int           sface, sxray, sback;
    int           chg[4];       /* x0 y0 x1 y1, the last two outside */
    int           slid;         /* ... but now it is shown moved */
    ed_scene      scn;
    ed_style      style;
    int           scene;        /* index in ed_ts_names, -1 none */

    int           nav;          /* NAV_* */
    int           nav_btn;
    int           nav_shift;    /* Shift switches orbit and pan mid-drag:
                                   a drag that began as an orbit */
    int           lx, ly, px, py;
    ed_v3         pivot;        /* Ctrl+drag zoom center */
    double        pan_d;        /* the depth a pan holds (0: target's) */
    ed_camera     pend;         /* camera at the press, for history */
    int           pend_ok;
    Time          ob_time;      /* last orbit-button press: double-click */
    int           ob_x, ob_y;
    int           zwin;         /* Zoom Window armed */
    ed_oitem      ov[ED_TOOL_OV + MARKS + 1];
    ed_oitem      zrect;        /* the zoom-window rectangle */
    int           nov;

    ed_tctx       tc;           /* the active tool's context */
    ed_camera     lcam;         /* the camera in the editing context */
    ed_icache     ic;
    int           tool_down;    /* the left button went to the tool */
    Time          lt;           /* left clicks, for double and triple */
    int           lcx, lcy, clicks;
    Cursor        cur[NCUR];
    XtIntervalId  rest;         /* the pointer rests: inference memory */
    int           ctx_down;     /* the context menu's button, down: the
                                   menu comes on its release */
    ed_h          hface;        /* the tool's face highlight drawn */

    int           lod_on;
    double        ms_t[ED_LOD_MAX + 1];  /* frame time per level: the
                                            better of its last two */
    double        ms_l[ED_LOD_MAX + 1];  /* ... the last one */
    int           skip[ED_LOD_MAX + 1];  /* frames it was too slow for */
    double        ms_e, ms_el;  /* the same of this edit's frames */
    double        ms_q, ms_ql;  /* ... of quick frames (backend.h) */
    int           noq;          /* no quick frame for this many frames */
    int           nwhole;       /* whole frames timed (ms_t[0]): 0, 1,
                                   many */
    double        qfrom;        /* QUICK_FROM */
    int           nedit;
    double        budget;       /* LOD_BUDGET */
    int           trace;        /* tell of each frame (a test) */
    int           nopart;       /* be can't draw a part of a frame */
    int           lod_now;
    int           need_full;
    int           ewire;        /* the last frame: Wireframe, an edit */
    int           nofig;        /* the view moves, frames are slow: without
                                   the scale figure until it stops */
    XtWorkProcId  work;
    XtWorkProcId  prep;         /* getting ready for quick frames */

    ed_camera     hist[HIST_MAX];
    int           nhist;
    double        hist_t;

    int           anim;
    ed_camera     anim_a, anim_b;
    double        anim_t0;

    int           spinning;
    XtIntervalId  timer;
    XtWorkProcId  twork;        /* ... or at once: frames are slow */
    XtIntervalId  settle;       /* a new size, acted on once it holds */

    char          hw_why[3][96];    /* why OpenGL, PHIGS, PEX do not
                                       draw here; "": it does */
    double        nt[3], nr[3]; /* the 3D mouse (ed_vp_ndof) */
    int           ndof_live;    /* the view moves by it */
    int           ndof_piv;     /* ... about piv, not the target */
    ed_v3         piv;
    unsigned int  mods;         /* Shift, Ctrl held when it started */
    double        ndof_t;       /* when it last sent motion */
    double        last_t;

    int           show_fps;
    int           frames;       /* frame-rate meter */
    double        fps_t0;       /* 0 = restart on the next frame */
    double        last_ms;      /* draw time of the last frame */
    double        sum_ms;       /* draw time of the frames counted */
    double        test_t0, test_end;    /* -fps N */
    int           test_frames;
    double        test_ms;      /* ... their draw time */
};

static void da_size(ed_viewport *vp, int *w, int *h)
{
    Dimension dw = 0, dh = 0;
    Arg args[2];

    XtSetArg(args[0], XmNwidth, &dw);
    XtSetArg(args[1], XmNheight, &dh);
    XtGetValues(vp->app->da, args, 2);
    *w = dw > 0 ? (int)dw : 1;
    *h = dh > 0 ? (int)dh : 1;
}

/* ---- status bar ---------------------------------------------------- */

static void hint_idle(ed_viewport *vp)
{
    ed_app *a = vp->app;

    if (vp->zwin)
        ed_app_hint(a, a->res.hint_zwin);
    else if (vp->tc.refused)
        ed_app_hint(a, a->res.hints[ED_HINT_REFUSED]);
    else
        ed_app_hint(a, a->res.hints[vp->tc.hint]);
}

static const char *nav_word(ed_viewport *vp)
{
    ed_res *r = &vp->app->res;

    switch (vp->nav) {
    case NAV_PAN:
        return r->w_pan;
    case NAV_ZOOM:
        return r->w_zoom;
    case NAV_ORBIT:
        return r->w_orbit;
    }
    return vp->spinning ? r->w_spin : r->w_view;
}

/* Count frames; show the rate about once a second while spinning, or
   while navigating with Debug > Show Frame Rate on. */
static void count_frame(ed_viewport *vp)
{
    char buf[128];
    double now = ed_time_ms(), dt;

    if (vp->test_end > 0.0 && now >= vp->test_t0) {
        vp->test_frames++;
        vp->test_ms += vp->last_ms;
    }
    if (!vp->spinning && !vp->show_fps)
        return;
    if (vp->fps_t0 <= 0.0) {
        vp->fps_t0 = now;
        vp->frames = 0;
        vp->sum_ms = 0.0;
        return;
    }
    vp->frames++;
    vp->sum_ms += vp->last_ms;
    dt = now - vp->fps_t0;
    if (dt < 1000.0)
        return;
    /* frames per second of wall time (what the user sees), and the
       draw time per frame (what the machine could do) */
    ed_snprintf(buf, sizeof buf, "%s   %.1f fps, %.0f ms %s, %d %s%s",
                nav_word(vp), vp->frames * 1000.0 / dt,
                vp->sum_ms / vp->frames, vp->app->res.w_frame,
                vp->scn.edges, vp->app->res.w_edges,
                vp->lod_now > 0 ? " (LOD)" : "");
    ed_app_hint(vp->app, buf);
    vp->fps_t0 = now;
    vp->frames = 0;
    vp->sum_ms = 0.0;
}

/* ---- drawing ------------------------------------------------------- */

/* Peek at the queue without taking anything out of it.  char *, not
   XPointer (the same type): X11R4 (IRIX 4) has no XPointer. */
static Bool peek(Display *d, XEvent *ev, char *arg)
{
    ED_UNUSED(d);
    switch (ev->type) {
    case ButtonPress:
    case ButtonRelease:
    case MotionNotify:
    case KeyPress:
        *(int *)arg = 1;
    }
    return False;
}

static int poll_input(void *arg)
{
    ed_viewport *vp = (ed_viewport *)arg;
    XEvent ev;
    int seen = 0;

    if (XEventsQueued(vp->app->dpy, QueuedAfterFlush) == 0)
        return 0;
    XCheckIfEvent(vp->app->dpy, &ev, peek, (char *)&seen);
    return seen;
}

/* The overlay list: the guide points, the tool's feedback (not while
   the camera moves), then the zoom-window rectangle. */
static int overlays(ed_viewport *vp)
{
    int n, i;

    n = ed_ms_marks(&vp->ms, &vp->cam, vp->ov, MARKS);
    if (vp->nav == NAV_NONE && !vp->anim && !vp->spinning)
        for (i = 0; i < vp->tc.nov; i++)
            vp->ov[n++] = vp->tc.ov[i];
    if (vp->nov)
        vp->ov[n++] = vp->zrect;
    return n;
}

/* r changed too (NULL: who knows what). */
static void changed(ed_viewport *vp, const int *r)
{
    int *c = vp->chg;

    if (r == NULL) {
        vp->seen = 0;
        return;
    }
    if (r[0] >= r[2] || r[1] >= r[3])
        return;
    if (c[0] >= c[2] || c[1] >= c[3]) {
        memcpy(c, r, sizeof vp->chg);
        return;
    }
    c[0] = ED_MIN(c[0], r[0]);
    c[1] = ED_MIN(c[1], r[1]);
    c[2] = ED_MAX(c[2], r[2]);
    c[3] = ED_MAX(c[3], r[3]);
}

static void snapshot(ed_viewport *vp)
{
    ed_msnap t;
    int r[4];

    if (vp->seen) {
        t = vp->was;
        vp->was = vp->ms;
        vp->ms = t;
    }
    vp->hface = vp->tc.hface;
    vp->ms.nosym = vp->app->no_sects;
    vp->ms.nocut = vp->app->no_cuts;
    ed_ms_build(&vp->ms, &vp->app->model, vp->app->show_hidden, vp->hface);
    ed_ms_attach(&vp->ms, &vp->scn, vp->app->show_hidden);
    if (vp->seen)
        changed(vp, ed_ms_diff(&vp->was, &vp->ms, &vp->scam, r) ? r : NULL);
    vp->dirty = 0;
}

/* Vertices of the active set moved, nothing else (ED_MD_MOVE). */
static void slide(ed_viewport *vp)
{
    ed_model *m = &vp->app->model;
    int r[4], ok;

    if (vp->ms.cut) {           /* the cut is not where it was */
        snapshot(vp);
        vp->late = 1;
        return;
    }
    ok = ed_ms_slide(&vp->ms, m, m->mv.a, m->mv.n, vp->seen ? &vp->scam :
                     &vp->cam, r);
    ed_ms_attach(&vp->ms, &vp->scn, vp->app->show_hidden);
    changed(vp, ok ? r : NULL);
    vp->late = 1;
}

/* Can the next frame, in Shaded and the like, be drawn only where the
   model changed?  After ed_scn_build. */
static int only_part(ed_viewport *vp)
{
    ed_app *a = vp->app;
    int k;

    if (!vp->seen || vp->be->part == NULL || a->face_style != vp->sface ||
        a->xray != vp->sxray || a->backedges != vp->sback ||
        memcmp(&vp->style, &vp->sstyle, sizeof vp->style) != 0 ||
        !ed_cam_same(&vp->cam, &vp->scam))
        return 0;
    ed_scn_depth(&vp->scn, &vp->ms.allf);
    k = vp->be->part(vp->be, &vp->cam, &vp->ms.allf, vp->chg);
    if (k < 0)
        vp->nopart = 1;
    return k > 0;
}

/* A frame's time: one slow frame (the machine did something else) does
   not count. */
static void took(double *best, double *last, double dt)
{
    *best = *last > 0.0 ? ED_MIN(*last, dt) : dt;
    *last = dt;
}

static void forget_times(ed_viewport *vp)
{
    int i;

    for (i = 0; i <= ED_LOD_MAX; i++)
        vp->ms_t[i] = vp->ms_l[i] = 0.0;
    vp->ms_q = vp->ms_ql = 0.0;
    vp->noq = 0;
    vp->nwhole = 0;
}

/* A tool changes the model as the mouse moves (an operation is open:
   Push/Pull, Move, Rotate ...) and the frames are too slow for that:
   Wireframe until the change ends (View > Face Style > Wireframe While
   Editing).  Frames that draw only what changed may be fast enough
   where whole ones are not: the first ones tell. */
static int edit_wire(ed_viewport *vp)
{
    ed_app *a = vp->app;

    return a->edit_wire && a->model.un.open &&
           a->face_style != ED_STYLE_WIRE &&
           (vp->nopart ? vp->ms_t[0] : vp->ms_e) > vp->budget;
}

/* Nothing else to do: get ready for quick frames of this model. */
static Boolean idle_prep(XtPointer client)
{
    ed_viewport *vp = (ed_viewport *)client;

    if (!vp->dirty && vp->be->prep(vp->be, &vp->ms.allf))
        return False;
    vp->prep = 0;
    return True;
}

/* Draw one frame.  Returns 0 if it was interrupted, -1 if lod is
   LOD_QUICK and there is none of this view (nothing is drawn), -2: there
   is none yet. */
static int render(ed_viewport *vp, int lod, int interruptible)
{
    ed_backend *be = vp->be;
    ed_bg bg;
    ed_style st = vp->style;
    double t0 = ed_time_ms(), t1, dt;
    int i, style = vp->app->face_style, slod = lod, ew = 0, part = 0;
    int quick = lod == LOD_QUICK;

    if (!vp->app->model.un.open) {
        vp->ms_e = vp->ms_el = 0.0;
        vp->nedit = 0;
    }
    if (vp->dirty)
        snapshot(vp);
    vp->late = 0;
    ed_cam_update(&vp->cam, vp->w, vp->h);
    ed_ms_profile(&vp->ms, &vp->cam);
    ed_ms_dims(&vp->ms, &vp->cam);
    t1 = ed_time_ms();
    /* navigation LOD: boxes for complex parts in Wireframe; with faces
       drawn, Wireframe (View > Face Style > Wireframe While Moving), else
       half resolution (the edges stay whole) */
    if (lod > 0 && vp->app->nav_wire && style != ED_STYLE_WIRE) {
        style = ED_STYLE_WIRE;
        slod = lod - 1;
    } else if (lod == 0 && edit_wire(vp)) {
        style = ED_STYLE_WIRE;      /* not a time for ms_t[0] */
        ew = 1;
    }
    if (vp->nofig)
        st.figure = 0;
    ed_scn_build(&vp->scn, &vp->cam, &st, style == ED_STYLE_WIRE ? slod : 0,
                 &bg);
    be->interruptible = interruptible;
    be->style = style;
    be->xray = vp->app->xray;
    be->backedges = vp->app->backedges;
    be->lod = slod;
    be->standin = style != vp->app->face_style;
    if (quick) {
        i = be->quick(be, &vp->cam, &vp->ms.allf);
        if (i <= 0)
            return i < 0 ? -2 : -1;
    }
    if (style != ED_STYLE_WIRE && lod == 0 && !vp->nofig)
        part = only_part(vp);
    vp->seen = vp->slid = 0;
    be->begin(be, &vp->cam, &bg);
    ed_scn_faces(&vp->scn, be, &vp->ms.allf);
    be->polys(be, &vp->ms.faces);
    for (i = 0; i < vp->scn.nb; i++)
        if (!be->lines(be, &vp->scn.b[i])) {
            vp->need_full = 1;
            return 0;
        }
    be->compose(be, vp->ov, overlays(vp));
    be->present(be);
    dt = ed_time_ms() - t0;
    vp->last_ms = dt;
    if (quick)
        took(&vp->ms_q, &vp->ms_ql, dt);
    else if (!ew && !part) {
        took(&vp->ms_t[lod], &vp->ms_l[lod], dt);
        if (lod == 0 && vp->nwhole < 2)
            vp->nwhole++;
    }
    if (vp->trace)
        fprintf(stderr, "frame: level %d%s%s%s, %.1f ms (model %.1f), "
                "%d %d %d %d\n", lod, quick ? ", quick" : "",
                ew ? ", edit wire" : "", part ? ", part" : "", dt, t1 - t0,
                vp->chg[0], vp->chg[1], vp->chg[2], vp->chg[3]);
    if (!quick)
        vp->skip[lod] = 0;
    if (style != ED_STYLE_WIRE && lod == 0 && !vp->nofig) {
        vp->seen = 1;
        vp->scam = vp->cam;
        vp->sstyle = vp->style;
        vp->sface = vp->app->face_style;
        vp->sxray = vp->app->xray;
        vp->sback = vp->app->backedges;
        memset(vp->chg, 0, sizeof vp->chg);
        if (vp->app->model.un.open) {
            /* the first frames of an edit: one whole one may have to
               be among them, and two tell more than one */
            vp->nedit++;
            if (part || vp->nedit > 1)
                took(&vp->ms_e, &vp->ms_el, dt);
            if (vp->nedit < 3 && vp->ms_e < 4.0 * vp->budget)
                vp->ms_e = 0.0;
        }
    }
    if (lod == 0 && !ew && style != ED_STYLE_WIRE && vp->lod_on &&
        vp->ms_t[0] > vp->qfrom && !vp->app->model.un.open &&
        be->prep != NULL && vp->prep == 0)
        vp->prep = XtAppAddWorkProc(vp->app->ctx, idle_prep, (XtPointer)vp);
    vp->lod_now = lod;
    vp->ewire = ew;
    vp->need_full = lod != 0 || ew || vp->nofig;
    return 1;
}

static int render(ed_viewport *vp, int lod, int interruptible);

/* Overlays moved: no model redraw, if the backend can do without. */
static void overlay_only(ed_viewport *vp)
{
    if (vp->slid) {             /* not on a picture that is not right */
        render(vp, 0, 0);
        return;
    }
    vp->be->compose(vp->be, vp->ov, overlays(vp));
    if (vp->be->redo) {
        vp->be->redo = 0;
        vp->seen = 0;
        render(vp, ED_MAX(vp->lod_now, 0), 0);
        return;
    }
    vp->be->present(vp->be);
}

static int nav_lod(ed_viewport *vp)
{
    int l;

    if (!vp->lod_on)
        return 0;
    for (l = 0; l < ED_LOD_MAX; l++)
        if (vp->ms_t[l] <= vp->budget)
            return l;
    return ED_LOD_MAX;
}

/* ... for the next frame: now and then a level that was too slow again
   (the view or the machine changed).  Not the whole picture: that is
   measured each time the view stops. */
static int next_lod(ed_viewport *vp)
{
    int l, n = nav_lod(vp);

    for (l = 1; l < n; l++)
        if (++vp->skip[l] > LOD_RETRY * vp->ms_t[l] / vp->budget)
            return l;
    return n;
}

/* Is a quick frame the thing to draw while the view moves?  Where whole
   ones are not fast, and quick ones are faster than those of level lod,
   which is next without them, or nearly as fast as they need to be. */
static int want_quick(ed_viewport *vp, int lod)
{
    if (!vp->lod_on || vp->be->quick == NULL ||
        vp->app->face_style == ED_STYLE_WIRE ||
        (lod == 0 && vp->ms_t[0] <= vp->qfrom))
        return 0;
    /* The first whole frame of a model is slower than the next ones
       (the colors, the tables): alone it does not tell.  A view that
       never rests (Debug > Spin) had only that one, and kept quick
       frames that took longer than the whole ones. */
    if (lod == 0 && vp->nwhole < 2)
        return 0;
    if (vp->noq > 0) {
        vp->noq--;
        return 0;
    }
    if (vp->ms_q > vp->ms_t[lod] && (lod == 0 || vp->ms_q > vp->budget)) {
        vp->noq = (int)(QUICK_RETRY * ED_MIN(vp->ms_q / vp->budget, 20.0)) +
                  QUICK_WAIT;
        vp->ms_q = vp->ms_ql = 0.0;     /* then measured again */
        return 0;
    }
    return 1;
}

/* A frame while the view moves: level lod if there is no quick one.
   Where whole ones are not fast, the scale figure is gone until the view
   stops: from the first to the last frame, whatever kind they are. */
static void moving(ed_viewport *vp, int lod)
{
    int r;

    if (vp->lod_on && (lod > 0 || vp->ms_t[0] > vp->qfrom))
        vp->nofig = 1;
    if (want_quick(vp, lod)) {
        r = render(vp, LOD_QUICK, 0);
        if (r >= 0)
            return;
        if (r == -1)
            vp->noq = QUICK_WAIT;
    }
    render(vp, lod, 0);
}

/* A pan or zoom that is too slow to draw: the last picture moved or
   stretched to about where it belongs (View > Face Style > Slide Picture
   to Pan, Zoom).  Right is what lies as deep as the target.  0: draw a
   frame: that picture is another one, or little of it would show. */
static int slide_view(ed_viewport *vp)
{
    ed_app *a = vp->app;
    const ed_camera *o = &vp->scam;
    ed_camera *c = &vp->cam;
    ed_v3 p;
    double t0 = ed_time_ms(), x0, y0, x1, y1, u0, v0, u1, v1, s, ox, oy;

    if (!a->nav_slide || !vp->lod_on || !vp->seen || vp->dirty ||
        vp->be->again == NULL || vp->ms_t[0] <= vp->budget ||
        (want_quick(vp, nav_lod(vp)) && vp->ms_q <= vp->budget) ||
        vp->chg[0] < vp->chg[2] || a->face_style != vp->sface ||
        a->xray != vp->sxray || a->backedges != vp->sback ||
        memcmp(&vp->style, &vp->sstyle, sizeof vp->style) != 0)
        return 0;
    ed_cam_update(c, vp->w, vp->h);
    if (c->yaw != o->yaw || c->pitch != o->pitch || c->fov != o->fov ||
        c->ortho != o->ortho || c->w != o->w || c->h != o->h)
        return 0;
    p = ed_v3_add(c->target, ed_v3_scale(c->right, 100.0 / c->scale));
    if (!ed_cam_project(o, c->target, &x0, &y0) ||
        !ed_cam_project(o, p, &x1, &y1) ||
        !ed_cam_project(c, c->target, &u0, &v0) ||
        !ed_cam_project(c, p, &u1, &v1) || x1 - x0 < 1.0)
        return 0;
    s = (u1 - u0) / (x1 - x0);
    if (fabs(s - 1.0) < 1e-6)
        s = 1.0;
    ox = u0 - s * x0;
    oy = v0 - s * y0;
    /* what of the view it covers */
    u0 = ED_MIN(ox + s * c->w, (double)c->w) - ED_MAX(ox, 0.0);
    v0 = ED_MIN(oy + s * c->h, (double)c->h) - ED_MAX(oy, 0.0);
    if (s > 3.0 || u0 <= 0.0 || v0 <= 0.0 ||
        u0 * v0 < 0.4 * c->w * c->h || !vp->be->again(vp->be, s, ox, oy))
        return 0;
    vp->last_ms = ed_time_ms() - t0;
    if (vp->trace)
        fprintf(stderr, "frame: slid, %.1f ms, x %.2f %+.1f %+.1f\n",
                vp->last_ms, s, ox, oy);
    vp->slid = 1;
    vp->lod_now = 0;
    vp->ewire = 0;
    vp->need_full = 1;
    return 1;
}

static Boolean idle_full(XtPointer client)
{
    ed_viewport *vp = (ed_viewport *)client;

    if (vp->nav != NAV_NONE || vp->anim || vp->spinning || vp->ndof_live ||
        !vp->need_full) {
        vp->work = 0;           /* whoever stops will ask again */
        return True;
    }
    vp->nofig = 0;
    if (!render(vp, 0, 1))
        return False;           /* interrupted: again when idle */
    vp->work = 0;
    return True;
}

static void request_full(ed_viewport *vp)
{
    if (vp->need_full && vp->work == 0)
        vp->work = XtAppAddWorkProc(vp->app->ctx, idle_full, (XtPointer)vp);
}

/* The camera moved: a quick frame now, full quality when idle. */
static void moved(ed_viewport *vp)
{
    if (!slide_view(vp))
        moving(vp, next_lod(vp));
    count_frame(vp);
    request_full(vp);
}

/* ---- the tool ------------------------------------------------------ */

static void tool_ctx(ed_viewport *vp)
{
    ed_plane pl;

    ed_tl_setup(&vp->tc, &vp->cam, &vp->lcam, vp->w, vp->h);
    vp->tc.hidden = vp->app->show_hidden;
    vp->tc.nocut = vp->app->no_cuts;
    vp->tc.nosect = vp->app->no_sects;
    /* what a face hides is no snap point, where faces hide things */
    vp->tc.ic->faces = vp->app->face_style != ED_STYLE_WIRE &&
                       !vp->app->xray && !vp->app->backedges;
    /* the section cut's lines and caps are snap points too: as the
       model is now */
    if (vp->dirty && (vp->ms.cut || ed_md_sect_plane(&vp->app->model, &pl)))
        snapshot(vp);
    ed_ms_cut_infer(&vp->ms, &vp->app->model, vp->tc.ic);
    vp->tc.clip = vp->app->placing ? &vp->app->place : &vp->app->clip;
}

/* the tool asked for another tool (Paste: Select after the click) */
static void next_tool(ed_viewport *vp)
{
    const ed_tool *t = vp->tc.next;

    if (t != NULL) {
        vp->tc.next = NULL;
        ed_vp_tool(vp, t);
    }
}

/* After the tool ran: deliver model changes, redraw what changed and
   show the tool's hint and Measurements text. */
static void sync(ed_viewport *vp)
{
    ed_app *a = vp->app;

    ed_md_notify(&a->model);
    if (vp->tc.hface != vp->hface)
        vp->dirty = 1;
    /* an edit drawn in Wireframe ended: the faces again */
    if (vp->dirty || vp->late || (vp->ewire && !edit_wire(vp)))
        render(vp, 0, 0);
    else
        overlay_only(vp);
    if (vp->nav == NAV_NONE && !vp->spinning)
        hint_idle(vp);
    ed_app_vcb(a, vp->tc.label, vp->tc.vcb);
}

static void model_cb(void *ctx, int what)
{
    ed_viewport *vp = (ed_viewport *)ctx;

    if (what & (ED_MD_GEOM | ED_MD_SEL | ED_MD_CTX))
        vp->dirty = 1;
    else if ((what & ED_MD_MOVE) && !vp->dirty)
        slide(vp);
    if (what & (ED_MD_UNDO | ED_MD_SEL))
        ed_menus_refresh(vp->app);
}

/* The pointer rested on a point or edge: remember it (UX_SPEC 6.5). */
static void rest_cb(XtPointer client, XtIntervalId *id)
{
    ed_viewport *vp = (ed_viewport *)client;

    ED_UNUSED(id);
    vp->rest = 0;
    ed_inf_remember(&vp->ic);
}

static void tool_event(ed_viewport *vp, int type, int x, int y,
                       unsigned int state, int clicks)
{
    ed_tev e;

    if (vp->app->tool == NULL)
        return;
    e.type = type;
    e.x = x;
    e.y = y;
    e.mods = ((state & ShiftMask) ? ED_TM_SHIFT : 0) |
             ((state & ControlMask) ? ED_TM_CTRL : 0) |
             ((state & ed_keys_alt()) ? ED_TM_ALT : 0);
    e.clicks = clicks;
    if (type == ED_TE_PRESS)
        vp->tc.refused = 0;
    tool_ctx(vp);
    vp->app->tool->event(&vp->tc, &e);
    sync(vp);
    next_tool(vp);
    if (vp->rest != 0)
        XtRemoveTimeOut(vp->rest);
    vp->rest = type == ED_TE_MOTION ?
               XtAppAddTimeOut(vp->app->ctx, ED_INF_REST, rest_cb,
                               (XtPointer)vp) : 0;
}

/* the camera stopped: the tool's feedback follows it */
static void tool_refresh(ed_viewport *vp)
{
    if (vp->app->tool == NULL)
        return;
    tool_ctx(vp);
    vp->app->tool->refresh(&vp->tc);
}

void ed_vp_tool(ed_viewport *vp, const ed_tool *t)
{
    ed_app *a = vp->app;
    int k = 0;

    if (t != &ed_tool_paste)
        a->placing = 0;
    tool_ctx(vp);
    if (a->tool != NULL)
        a->tool->cancel(&vp->tc);
    a->tool = t;
    vp->tc.refused = 0;
    vp->tc.next = NULL;
    t->activate(&vp->tc);
    if (t == &ed_tool_line || t == &ed_tool_rect || t == &ed_tool_circle ||
        t == &ed_tool_polygon || t == &ed_tool_arc)
        k = 1;
    else if (t == &ed_tool_pushpull)
        k = 6;
    else if (t == &ed_tool_move || t == &ed_tool_paste)
        k = 4;
    else if (t == &ed_tool_rotate)
        k = 3;
    else if (t == &ed_tool_tape || t == &ed_tool_protractor ||
             t == &ed_tool_dim)
        k = 7;
    else if (t == &ed_tool_offset)
        k = 6;
    else if (t == &ed_tool_scale)
        k = 5;
    else if (t == &ed_tool_eraser)
        k = 2;
    else if (t == &ed_tool_orbit)
        k = 3;
    else if (t == &ed_tool_pan)
        k = 4;
    else if (t == &ed_tool_zoom)
        k = 5;
    XDefineCursor(a->dpy, vp->win, vp->cur[k]);
    sync(vp);
    ed_menus_refresh(a);
    next_tool(vp);
}

int ed_vp_vcb(ed_viewport *vp, const char *text)
{
    ed_vcb v;
    int used;

    if (vp->app->tool == NULL ||
        !ed_vcb_parse(text, vp->app->model.units, &v)) {
        ed_app_hint(vp->app, vp->app->res.hints[ED_HINT_BADVALUE]);
        return 0;
    }
    tool_ctx(vp);
    vp->tc.refused = 0;
    used = vp->app->tool->vcb(&vp->tc, &v);
    sync(vp);
    if (!used)
        ed_app_hint(vp->app, vp->app->res.hints[ED_HINT_BADVALUE]);
    return used;
}

void ed_vp_key(ed_viewport *vp, int key)
{
    if (vp->app->tool == NULL)
        return;
    tool_ctx(vp);
    vp->app->tool->key(&vp->tc, key);
    sync(vp);
}

void ed_vp_changed(ed_viewport *vp)
{
    sync(vp);
}

void ed_vp_undo(ed_viewport *vp, int redo)
{
    ed_app *a = vp->app;

    tool_ctx(vp);
    if (a->tool != NULL)
        a->tool->cancel(&vp->tc);
    if (redo)
        ed_md_redo(&a->model);
    else
        ed_md_undo(&a->model);
    sync(vp);
}

/* ---- timer: spin, animation, -fps test ----------------------------- */

static void tick(XtPointer client, XtIntervalId *id);
static void ndof_step(ed_viewport *vp, double dt);
static void ndof_stop(ed_viewport *vp);

/* Devices send motion all the time the cap is off center: this long
   with none, and it is at rest (Blender: MOTION_TEST_IDLE_MS) */
#define NDOF_IDLE_MS 100.0

static Boolean tick_now(XtPointer client)
{
    ((ed_viewport *)client)->twork = 0;
    tick(client, NULL);
    return True;
}

/* The next frame of a spin or animation.  Old systems round a timer up
   to a clock tick or two (10 to 20 ms on HP-UX): when a frame takes
   longer than that anyway, go on as soon as no event waits. */
static void arm(ed_viewport *vp)
{
    if (vp->timer != 0 || vp->twork != 0 ||
        !(vp->spinning || vp->anim || vp->ndof_live))
        return;
    if (vp->last_ms > TICK_MS)
        vp->twork = XtAppAddWorkProc(vp->app->ctx, tick_now, (XtPointer)vp);
    else
        vp->timer = XtAppAddTimeOut(vp->app->ctx, TICK_MS, tick,
                                    (XtPointer)vp);
}

static void fps_report(ed_viewport *vp, double now)
{
    double secs = (now - vp->test_t0) / 1000.0;

    /* the spin waits a clock tick between frames: the draw time tells
       what a frame costs */
    printf("etchdown: -fps %s: %d edges, %dx%d, %d frames in %.1f s = "
           "%.1f fps, %.1f ms a frame to draw\n",
           vp->scene >= 0 ? ed_ts_names[vp->scene] : "model",
           vp->scn.edges, vp->w, vp->h, vp->test_frames, secs,
           secs > 0.0 ? vp->test_frames / secs : 0.0,
           vp->test_frames > 0 ? vp->test_ms / vp->test_frames : 0.0);
    fflush(stdout);
    vp->test_end = 0.0;
    ed_app_quit(vp->app);
}

static void tick(XtPointer client, XtIntervalId *id)
{
    ed_viewport *vp = (ed_viewport *)client;
    double now = ed_time_ms(), t, dt;

    ED_UNUSED(id);
    vp->timer = 0;
    if (vp->anim) {
        t = (now - vp->anim_t0) / ANIM_MS;
        if (t >= 1.0) {
            vp->anim = 0;
            vp->cam = vp->anim_b;
        } else {
            t = t * t * (3.0 - 2.0 * t);        /* ease in and out */
            ed_nav_lerp(&vp->cam, &vp->anim_a, &vp->anim_b, t);
        }
        if (!vp->anim)
            tool_refresh(vp);
        moving(vp, next_lod(vp));
        if (vp->last_ms > ANIM_SLOW)
            vp->anim_t0 = now - ANIM_MS;        /* too slow: jump */
        if (!vp->anim)
            request_full(vp);
    } else if (vp->spinning) {
        dt = now - vp->last_t;
        if (dt < 0.0 || dt > 250.0)
            dt = 250.0;
        ed_cam_orbit(&vp->cam, SPIN_RATE * dt / 1000.0, 0.0);
        moving(vp, 0);
        count_frame(vp);
    } else if (vp->ndof_live && now - vp->ndof_t > NDOF_IDLE_MS) {
        ndof_stop(vp);
    } else if (vp->ndof_live) {
        dt = now - vp->last_t;
        if (dt < 0.0 || dt > 250.0)
            dt = 250.0;
        ndof_step(vp, dt / 1000.0);
        moving(vp, next_lod(vp));
        count_frame(vp);
    }
    vp->last_t = now;
    if (vp->test_end > 0.0 && now >= vp->test_end)
        fps_report(vp, now);
    arm(vp);
}

static void set_spin(ed_viewport *vp, int on)
{
    on = on ? 1 : 0;
    if (on == vp->spinning)
        return;
    vp->spinning = on;
    vp->fps_t0 = 0.0;
    vp->last_t = ed_time_ms();
    if (on) {
        arm(vp);
    } else {
        tool_refresh(vp);
        hint_idle(vp);
        request_full(vp);
    }
}

/* ---- camera history and menu moves --------------------------------- */

static void push_hist(ed_viewport *vp, const ed_camera *c)
{
    int i;

    if (vp->nhist == HIST_MAX) {
        for (i = 1; i < HIST_MAX; i++)
            vp->hist[i - 1] = vp->hist[i];
        vp->nhist--;
    }
    vp->hist[vp->nhist++] = *c;
    vp->hist_t = ed_time_ms();
}

/* Go to dst: animated when frames are fast enough, else a jump. */
static void go_to(ed_viewport *vp, const ed_camera *dst, int remember)
{
    if (remember)
        push_hist(vp, &vp->cam);
    set_spin(vp, 0);
    vp->anim_a = vp->cam;
    vp->anim_b = *dst;
    if (vp->ms_t[nav_lod(vp)] > ANIM_SLOW || dst->ortho != vp->cam.ortho) {
        vp->anim = 0;
        vp->cam = *dst;
        tool_refresh(vp);
        moved(vp);
        return;
    }
    vp->anim = 1;
    vp->anim_t0 = ed_time_ms();
    arm(vp);
}

static void fit(ed_viewport *vp, ed_camera *c)
{
    ed_v3 p[7];
    int n = 0;

    if (vp->dirty)
        snapshot(vp);
    ed_cam_update(c, vp->w, vp->h);
    if (vp->ms.mesh.nv > 0) {
        ed_nav_fit_pts(c, vp->ms.mesh.v, vp->ms.mesh.nv);
        return;
    }
    /* an empty model: the bed's floor and the banana, as shown */
    if (vp->style.bed) {
        p[n++] = ed_v3_make(0.0, 0.0, 0.0);
        p[n++] = ed_v3_make(vp->app->bed.x, 0.0, 0.0);
        p[n++] = ed_v3_make(vp->app->bed.x, vp->app->bed.y, 0.0);
        p[n++] = ed_v3_make(0.0, vp->app->bed.y, 0.0);
    }
    if (vp->style.figure) {
        p[n++] = ed_v3_make(ED_FIG_X - 60.0, ED_FIG_Y, 0.0);
        p[n++] = ed_v3_make(ED_FIG_X + 60.0, ED_FIG_Y, 0.0);
        p[n++] = ed_v3_make(ED_FIG_X, ED_FIG_Y, 190.0);
    }
    if (n > 0)
        ed_nav_fit_pts(c, p, n);
}

void ed_vp_zoom_to(ed_viewport *vp, const ed_v3 *p, int n)
{
    ed_camera c = vp->anim ? vp->anim_b : vp->cam;
    ed_box b, all;
    ed_v3 q[8], m;
    double r, rmin;
    int i;

    if (vp->nav != NAV_NONE || n <= 0)
        return;
    if (vp->dirty)
        snapshot(vp);
    ed_cam_update(&c, vp->w, vp->h);
    /* a tiny issue still shows some of what is around it */
    ed_box_clear(&b);
    for (i = 0; i < n; i++)
        ed_box_add(&b, p[i]);
    ed_box_clear(&all);
    for (i = 0; i < vp->ms.mesh.nv; i++)
        ed_box_add(&all, vp->ms.mesh.v[i]);
    r = ed_box_radius(&b);
    rmin = all.empty ? 0.0 : ed_box_radius(&all) / 8.0;
    if (r >= rmin) {
        ed_nav_fit_pts(&c, p, n);
    } else {
        m = ed_box_center(&b);
        for (i = 0; i < 8; i++)
            q[i] = ed_v3_add(m, ed_v3_make(i & 1 ? rmin : -rmin,
                                           i & 2 ? rmin : -rmin,
                                           i & 4 ? rmin : -rmin));
        ed_nav_fit_pts(&c, q, 8);
    }
    go_to(vp, &c, 1);
}

static ed_v3 pick(ed_viewport *vp, int x, int y)
{
    ed_v3 p;

    if (vp->dirty)
        snapshot(vp);
    ed_cam_update(&vp->cam, vp->w, vp->h);
    ed_nav_pick(&vp->cam, vp->ms.mesh.v, vp->ms.mesh.e, vp->ms.mesh.ne,
                (double)x, (double)y, APERTURE, &p);
    return p;
}

/* The depth that a pan from pixel (x, y) holds (ed_nav_grab_depth):
   an edge, a face or the ground there. */
static double grab_depth(ed_viewport *vp, int x, int y)
{
    ed_model *m = &vp->app->model;
    ed_v3 f;
    int face;

    if (vp->dirty)
        snapshot(vp);
    ed_cam_update(&vp->cam, vp->w, vp->h);
    face = ed_pick_surface(&vp->cam, &m->s, m->sets, m->nsets, (double)x,
                           (double)y, &f);
    return ed_nav_grab_depth(&vp->cam, vp->ms.mesh.v, vp->ms.mesh.e,
                             vp->ms.mesh.ne, (double)x, (double)y,
                             APERTURE, face ? &f : NULL);
}

/* Zoom a step about pixel (x, y), as one wheel click or PageUp. */
static void zoom_step(ed_viewport *vp, int x, int y, double f)
{
    if (ed_time_ms() - vp->hist_t > HIST_GAP)
        push_hist(vp, &vp->cam);
    else
        vp->hist_t = ed_time_ms();
    vp->anim = 0;
    ed_nav_zoom_about(&vp->cam, pick(vp, x, y), f);
    tool_refresh(vp);
    moved(vp);
}

static void reset_camera(ed_viewport *vp)
{
    ed_cam_init(&vp->cam);
    vp->cam.dist = EMPTY_DIST;
    fit(vp, &vp->cam);
    vp->nhist = 0;
    forget_times(vp);           /* new model: timings unknown */
}

static void load_scene(ed_viewport *vp, int idx)
{
    ed_app *a = vp->app;

    tool_ctx(vp);
    if (a->tool != NULL)
        a->tool->cancel(&vp->tc);
    vp->scene = idx;
    if (idx >= 0)
        ed_ts_model(&a->model, ed_ts_names[idx]);
    else
        ed_md_new(&a->model);
    ed_md_changed(&a->model, ED_MD_GEOM);
    ed_md_notify(&a->model);
    snapshot(vp);
    if (a->verbose)
        fprintf(stderr, "etchdown: scene %s: %d vertices, %d edges, %d "
                "faces, %d parts\n", idx >= 0 ? ed_ts_names[idx] : "empty",
                ed_g_count(&a->model.s, ED_GV),
                ed_g_count(&a->model.s, ED_GE),
                ed_g_count(&a->model.s, ED_GF), vp->ms.mesh.np);
    vp->anim = 0;
    reset_camera(vp);
}

void ed_vp_new(ed_viewport *vp)
{
    load_scene(vp, -1);
    tool_refresh(vp);
    render(vp, 0, 0);
    sync(vp);
}

static void zwin_cancel(ed_viewport *vp);

void ed_vp_stop(ed_viewport *vp)
{
    if (vp->zwin || vp->nav == NAV_ZWIN)
        zwin_cancel(vp);
    tool_ctx(vp);
    if (vp->app->tool != NULL)
        vp->app->tool->cancel(&vp->tc);
    vp->anim = 0;
    set_spin(vp, 0);
}

void ed_vp_bedsize(ed_viewport *vp)
{
    ed_app *a = vp->app;

    ed_scn_set_bed(&vp->scn, a->bed.x, a->bed.y, a->bed.z);
    vp->dirty = 1;
    vp->seen = 0;
    moved(vp);
}

void ed_vp_opened(ed_viewport *vp, const ed_camera *cam)
{
    ed_app *a = vp->app;

    vp->scene = -1;
    ed_md_changed(&a->model, ED_MD_GEOM);
    ed_md_notify(&a->model);
    snapshot(vp);
    vp->anim = 0;
    reset_camera(vp);           /* zoom extents */
    if (cam != NULL) {
        vp->cam.target = cam->target;
        vp->cam.yaw = cam->yaw;
        vp->cam.pitch = cam->pitch;
        vp->cam.dist = cam->dist;
        vp->cam.fov = cam->fov;
        vp->cam.ortho = cam->ortho;
        ed_cam_update(&vp->cam, vp->w, vp->h);
    }
    tool_refresh(vp);
    render(vp, 0, 0);
    sync(vp);
}

const ed_camera *ed_vp_camera(ed_viewport *vp)
{
    return vp->anim ? &vp->anim_b : &vp->cam;
}

static void zwin_cancel(ed_viewport *vp)
{
    int had = vp->nov;

    if (vp->nav == NAV_ZWIN)
        vp->nav = NAV_NONE;
    vp->zwin = 0;
    vp->nov = 0;
    if (had)
        overlay_only(vp);
    hint_idle(vp);
}

void ed_vp_command(ed_viewport *vp, int cmd, int arg)
{
    ed_camera c = vp->anim ? vp->anim_b : vp->cam;

    if (vp->nav != NAV_NONE)
        return;                 /* not in the middle of a drag */
    ed_cam_update(&c, vp->w, vp->h);
    switch (cmd) {
    case ED_VC_VIEW:
        ed_nav_std(&c, arg);
        go_to(vp, &c, 1);
        break;
    case ED_VC_PREVIOUS:
        if (vp->nhist > 0) {
            c = vp->hist[--vp->nhist];
            go_to(vp, &c, 0);
        }
        break;
    case ED_VC_EXTENTS:
        fit(vp, &c);
        go_to(vp, &c, 1);
        break;
    case ED_VC_RESET:           /* as at the start: the default camera */
        ed_cam_init(&c);
        c.dist = EMPTY_DIST;
        fit(vp, &c);
        go_to(vp, &c, 1);
        break;
    case ED_VC_ZWINDOW:
        vp->zwin = 1;
        hint_idle(vp);
        break;
    case ED_VC_ZIN:
    case ED_VC_ZOUT:
        zoom_step(vp, vp->w / 2, vp->h / 2,
                  cmd == ED_VC_ZIN ? KEY_STEP : 1.0 / KEY_STEP);
        break;
    case ED_VC_ORTHO:
        if ((arg != 0) != (c.ortho != 0)) {
            c.ortho = arg != 0;
            go_to(vp, &c, 1);
        }
        break;
    case ED_VC_AXES:
        vp->style.axes = arg;
        moved(vp);
        break;
    case ED_VC_GROUND:
        vp->style.ground = arg;
        moved(vp);
        break;
    case ED_VC_BED:
        vp->style.bed = arg;
        moved(vp);
        break;
    case ED_VC_FIGURE:
        vp->style.figure = arg;
        moved(vp);
        break;
    case ED_VC_HIDDEN:
        vp->app->show_hidden = arg;
        vp->dirty = 1;
        tool_refresh(vp);
        render(vp, 0, 0);
        break;
    case ED_VC_SECTS:
    case ED_VC_CUTS:
        if (cmd == ED_VC_SECTS)
            vp->app->no_sects = !arg;
        else
            vp->app->no_cuts = !arg;
        vp->dirty = 1;
        tool_refresh(vp);
        render(vp, 0, 0);
        break;
    case ED_VC_XRAY:
    case ED_VC_BACKEDGES:
        if (cmd == ED_VC_XRAY)
            vp->app->xray = arg;
        else
            vp->app->backedges = arg;
        render(vp, 0, 0);
        break;
    case ED_VC_STYLE:
        if (arg >= 0 && arg < ED_NSTYLE)
            vp->app->face_style = arg;
        forget_times(vp);       /* frame times change: measure again */
        render(vp, 0, 0);
        break;
    case ED_VC_SCENE:
        load_scene(vp, arg);
        tool_refresh(vp);
        moved(vp);
        sync(vp);
        break;
    case ED_VC_SPIN:
        set_spin(vp, arg);
        break;
    case ED_VC_FPS:
        vp->show_fps = arg;
        vp->fps_t0 = 0.0;
        if (!arg)
            hint_idle(vp);
        break;
    case ED_VC_LOD:
        vp->lod_on = arg;
        break;
    case ED_VC_NAVWIRE:
        vp->app->nav_wire = arg;
        forget_times(vp);       /* the levels draw otherwise now */
        break;
    case ED_VC_EDITWIRE:
        vp->app->edit_wire = arg;
        break;
    case ED_VC_NAVSLIDE:
        vp->app->nav_slide = arg;
        break;
    }
}

int ed_vp_state(ed_viewport *vp, int what)
{
    switch (what) {
    case ED_VS_ORTHO:
        return (vp->anim ? vp->anim_b : vp->cam).ortho;
    case ED_VS_AXES:
        return vp->style.axes;
    case ED_VS_GROUND:
        return vp->style.ground;
    case ED_VS_BED:
        return vp->style.bed;
    case ED_VS_FIGURE:
        return vp->style.figure;
    case ED_VS_SPIN:
        return vp->spinning;
    case ED_VS_FPS:
        return vp->show_fps;
    case ED_VS_LOD:
        return vp->lod_on;
    }
    return 0;
}

/* stop what the tool is doing (before a menu command acts) */
void ed_vp_cancel(ed_viewport *vp)
{
    if (vp->zwin || vp->nav == NAV_ZWIN) {
        zwin_cancel(vp);
        return;
    }
    if (vp->app->tool != NULL) {
        tool_ctx(vp);
        vp->app->tool->cancel(&vp->tc);
        sync(vp);
    }
}

void ed_vp_escape(ed_viewport *vp)
{
    int zw = vp->zwin || vp->nav == NAV_ZWIN;

    ed_vp_cancel(vp);
    if (zw)
        return;
    if (vp->app->tool == &ed_tool_paste) {
        ed_vp_tool(vp, &ed_tool_select);        /* Esc gives up Paste */
    } else if (vp->app->tool == &ed_tool_select &&
               vp->app->model.npath > 0) {
        ed_md_leave(&vp->app->model);   /* Esc in Select: close the group */
        sync(vp);
    }
}

void ed_vp_paste(ed_viewport *vp, int here)
{
    ed_app *a = vp->app;
    Window r, ch;
    int rx, ry, x, y;
    unsigned int st;

    if (a->placing && a->tool == &ed_tool_paste)
        ed_vp_tool(vp, &ed_tool_select);    /* Place gives way */
    a->placing = 0;

    if (here) {
        ed_vp_cancel(vp);
        tool_ctx(vp);
        if (ed_tl_paste_in_place(&vp->tc) == ED_G_FAIL)
            ed_app_hint(a, a->res.hints[ED_HINT_REFUSED]);
        sync(vp);
        return;
    }
    ed_vp_tool(vp, &ed_tool_paste);
    /* the pointer already over the view (Ctrl+V): show the paste now */
    if (a->tool == &ed_tool_paste &&
        XQueryPointer(a->dpy, vp->win, &r, &ch, &rx, &ry, &x, &y, &st) &&
        x >= 0 && y >= 0 && x < (int)vp->w && y < (int)vp->h)
        tool_event(vp, ED_TE_MOTION, x, y, st, 0);
}

/* what a->place holds hangs on the pointer, to place as a paste */
static void placing(ed_viewport *vp)
{
    ed_app *a = vp->app;
    Window r, ch;
    int rx, ry, x, y;
    unsigned int st;

    a->placing = 1;
    ed_vp_tool(vp, &ed_tool_paste);
    if (a->tool == &ed_tool_paste &&
        XQueryPointer(a->dpy, vp->win, &r, &ch, &rx, &ry, &x, &y, &st) &&
        x >= 0 && y >= 0 && x < (int)vp->w && y < (int)vp->h)
        tool_event(vp, ED_TE_MOTION, x, y, st, 0);
}

void ed_vp_place(ed_viewport *vp, int k)
{
    ed_app *a = vp->app;

    ed_vp_cancel(vp);
    if (a->tool == &ed_tool_paste)
        ed_vp_tool(vp, &ed_tool_select);
    ed_md_new(&a->place);
    ed_md_clip_def(&a->model, k, &a->place);
    placing(vp);
}

int ed_vp_place_text(ed_viewport *vp, const char *text, double size,
                     double depth)
{
    ed_app *a = vp->app;
    int rc;

    ed_vp_cancel(vp);
    if (a->tool == &ed_tool_paste)
        ed_vp_tool(vp, &ed_tool_select);
    rc = ed_md_text3d(&a->place, text, size, depth);
    if (rc == ED_G_OK)
        placing(vp);
    return rc;
}

void ed_vp_bed(ed_viewport *vp, int center)
{
    ed_app *a = vp->app;

    ed_vp_cancel(vp);
    tool_ctx(vp);
    if (ed_tl_bed(&vp->tc, center, a->bed.x, a->bed.y) == ED_G_FAIL)
        ed_app_hint(a, a->res.hints[ED_HINT_REFUSED]);
    sync(vp);
}

void ed_vp_fps_test(ed_viewport *vp, double secs)
{
    double now = ed_time_ms();

    vp->test_t0 = now + 1000.0;         /* one second to settle */
    vp->test_end = vp->test_t0 + secs * 1000.0;
    vp->test_frames = 0;
    vp->test_ms = 0.0;
    set_spin(vp, 1);
}

/* the tools' yes/no questions: a modal dialog */
static int vp_ask(ed_tctx *c, int what)
{
    return ed_app_ask((ed_app *)c->askctx, what);
}

/* ---- life cycle ---------------------------------------------------- */

/* why a 3D library does not draw here (k: 0 OpenGL, 1 PHIGS, 2 PEX) */
static void hw_note(ed_viewport *vp, int k, const char *why)
{
    ed_strlcpy(vp->hw_why[k], why, sizeof vp->hw_why[k]);
}

/* ... when it is not even tried: mode is its ED_HW_*, depth the
   visual's (PHIGS and PEX; 99 for OpenGL), other what draws already */
static const char *hw_untried(ed_viewport *vp, int mode, int depth,
                              const char *other)
{
    if (vp->pal.mono)
        return "a monochrome display";
    if (mode == ED_HW_OFF)
        return "off (an option, or slower in the speed test)";
    if (other != NULL)
        return strcmp(other, "PHIGS") == 0 ? "PHIGS draws"
                                           : "OpenGL draws";
    if (mode == ED_HW_AUTO && depth < ED_PEX_AUTO_DEPTH)
        return "not tried with fewer than 12 planes (an option tries)";
    return "not tried";
}

ed_viewport *ed_vp_create(ed_app *a)
{
    static const unsigned int shapes[NCUR] = {
        XC_left_ptr, XC_pencil, XC_draped_box, XC_exchange, XC_fleur,
        XC_sizing, XC_sb_v_double_arrow, XC_crosshair
    };
    ed_viewport *vp;
    XSetWindowAttributes swa;
    Window wins[3];
    ed_ovvis ov;
    char why[80];
    int i;

    vp = (ed_viewport *)ed_calloc(1, sizeof *vp);
    vp->app = a;
    da_size(vp, &vp->w, &vp->h);
    /* a real camera before the first tool setup: a zero field of view
       divides by zero, which traps on OSF/1 3.2 */
    ed_cam_init(&vp->cam);

    /* border_pixel and colormap must be given for a non-default visual */
    swa.background_pixmap = None;
    swa.border_pixel = 0;
    swa.colormap = a->cmap;
    swa.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | LeaveWindowMask;
    vp->win = XCreateWindow(a->dpy, XtWindow(a->da), 0, 0,
                            (unsigned int)vp->w, (unsigned int)vp->h, 0,
                            a->vis.depth, InputOutput, a->vis.visual,
                            CWBackPixmap | CWBorderPixel | CWColormap |
                            CWEventMask, &swa);
    XMapWindow(a->dpy, vp->win);
    for (i = 0; i < NCUR; i++)
        vp->cur[i] = XCreateFontCursor(a->dpy, shapes[i]);

    /* Ask the window manager to install the viewport's colormap. */
    if (!a->vis.is_default) {
        wins[0] = vp->win;
        wins[1] = XtWindow(a->top);
        XSetWMColormapWindows(a->dpy, XtWindow(a->top), wins, 2);
    }

    ed_xc_palette(&vp->pal, a->dpy, a->cmap, a->vis.cls, a->vis.depth,
                  a->vis.cmap_size, a->mono,
                  a->vis.is_default ? BlackPixel(a->dpy, a->scr) : 1UL,
                  a->vis.is_default ? WhitePixel(a->dpy, a->scr) : 0UL);
    vp->pal.visual = a->vis.visual;
    if (a->verbose)
        fprintf(stderr, "etchdown: palette: %s, %d cells, %d nearest, "
                "sky %s\n", vp->pal.mono ? "mono" : "color",
                vp->pal.ncells, vp->pal.nearest,
                vp->pal.nsky ? "gradient" : "flat");
    vp->be = ed_xw_create(a->dpy, vp->win, a->vis.depth, &vp->pal, vp->w,
                          vp->h, a->res.tip_font);
    vp->be->poll = poll_input;
    vp->be->poll_arg = (XtPointer)vp;
    /* (the notes are for Debug > Graphics Info) */
    hw_note(vp, 0, hw_untried(vp, a->ogl, 99, NULL));
    if (!vp->pal.mono && a->ogl != ED_HW_OFF) {
        why[0] = '\0';
        i = ed_xw_use_ogl(vp->be, a->ogl != ED_HW_AUTO ? 0 :
                          ed_vis_overlay(a->dpy, a->scr, a->vis.id, &ov)
                          ? 2 : 1, why, sizeof why);
        hw_note(vp, 0, i ? "" : why);
        if (a->verbose)
            fprintf(stderr, "etchdown: faces: %s\n",
                    i ? ed_xw_ogl(vp->be) : why);
    }
    hw_note(vp, 1, hw_untried(vp, a->phigs, a->vis.depth,
                              ed_xw_ogl(vp->be) != NULL ? "OpenGL"
                                                        : NULL));
    if (!vp->pal.mono && ed_xw_ogl(vp->be) == NULL &&
        (a->phigs == ED_HW_ON || (a->phigs == ED_HW_AUTO &&
                                  a->vis.depth >= ED_PEX_AUTO_DEPTH))) {
        why[0] = '\0';
        i = ed_xw_use_phigs(vp->be, why, sizeof why);
        hw_note(vp, 1, i ? "" : why);
        if (a->verbose)
            fprintf(stderr, "etchdown: faces: %s\n",
                    i ? ed_xw_phigs(vp->be) : why);
    }
    hw_note(vp, 2, hw_untried(vp, a->pex, a->vis.depth,
                              ed_xw_ogl(vp->be) != NULL ? "OpenGL" :
                              ed_xw_phigs(vp->be) != NULL ? "PHIGS"
                                                          : NULL));
    if (!vp->pal.mono && ed_xw_ogl(vp->be) == NULL &&
        ed_xw_phigs(vp->be) == NULL &&
        (a->pex == ED_HW_ON || (a->pex == ED_HW_AUTO &&
                                a->vis.depth >= ED_PEX_AUTO_DEPTH))) {
        why[0] = '\0';
        i = ed_xw_use_pex(vp->be, why, sizeof why);
        hw_note(vp, 2, i ? "" : why);
        if (a->verbose)
            fprintf(stderr, "etchdown: faces: %s\n",
                    i ? ed_xw_pex(vp->be) : why);
    }
    /* the overlays into the overlay planes, with colors of their own */
    if (!vp->pal.mono &&
        ed_vis_overlay(a->dpy, a->scr, a->vis.id, &ov) &&
        (wins[0] = ed_xw_use_ovl(vp->be, &ov)) != None) {
        wins[1] = vp->win;
        wins[2] = XtWindow(a->top);
        XSetWMColormapWindows(a->dpy, XtWindow(a->top), wins, 3);
        if (a->verbose)
            fprintf(stderr, "etchdown: overlays: overlay planes, visual "
                    "0x%lx, %d-bit, transparent %lu\n",
                    (unsigned long)XVisualIDFromVisual(ov.visual),
                    ov.depth, ov.tpix);
    }

    vp->style.axes = 1;
    vp->style.ground = 1;
    vp->style.mono = vp->pal.mono;
    vp->style.bed = a->res.show_bed && a->bed.x > 0.0;
    vp->style.figure = a->res.show_figure;
    vp->lod_on = 1;
    vp->budget = LOD_BUDGET;
    if (getenv("ETCHDOWN_BUDGET") != NULL)      /* (a test) */
        vp->budget = atof(getenv("ETCHDOWN_BUDGET"));
    vp->qfrom = QUICK_FROM;
    if (getenv("ETCHDOWN_QUICK") != NULL)       /* (a test) */
        vp->qfrom = atof(getenv("ETCHDOWN_QUICK"));
    vp->trace = getenv("ETCHDOWN_TRACE") != NULL;
    ed_ms_init(&vp->ms);
    ed_ms_init(&vp->was);
    ed_scn_init(&vp->scn);
    ed_scn_set_bed(&vp->scn, a->bed.x, a->bed.y, a->bed.z);
    ed_inf_init(&vp->ic);
    vp->tc.m = &a->model;
    vp->tc.ic = &vp->ic;
    vp->tc.tips = (const char *const *)a->res.tips;
    vp->tc.stips = (const char *const *)a->res.stips;
    vp->tc.ask = vp_ask;
    vp->tc.askctx = a;
    vp->tc.ap = APERTURE;
    ed_md_watch(&a->model, model_cb, vp);

    vp->scene = -1;
    for (i = 0; a->scene != NULL && ed_ts_names[i] != NULL; i++)
        if (ed_strcasecmp(a->scene, ed_ts_names[i]) == 0)
            vp->scene = i;
    load_scene(vp, vp->scene);
    a->tool = NULL;
    ed_vp_tool(vp, &ed_tool_select);
    render(vp, 0, 0);
    hint_idle(vp);
    if (a->spin)
        set_spin(vp, 1);
    return vp;
}

void ed_vp_destroy(ed_viewport *vp)
{
    int i;

    if (vp->timer != 0)
        XtRemoveTimeOut(vp->timer);
    if (vp->twork != 0)
        XtRemoveWorkProc(vp->twork);
    if (vp->work != 0)
        XtRemoveWorkProc(vp->work);
    if (vp->prep != 0)
        XtRemoveWorkProc(vp->prep);
    if (vp->rest != 0)
        XtRemoveTimeOut(vp->rest);
    if (vp->settle != 0)
        XtRemoveTimeOut(vp->settle);
    vp->be->close(vp->be);
    if (vp->app->verbose)
        fprintf(stderr, "etchdown: %d colors for materials%s\n",
                vp->pal.nmat, vp->pal.full ? " (colormap full)" : "");
    ed_xc_free(&vp->pal);
    ed_scn_free(&vp->scn);
    ed_ms_free(&vp->ms);
    ed_ms_free(&vp->was);
    ed_inf_free(&vp->ic);
    for (i = 0; i < NCUR; i++)
        XFreeCursor(vp->app->dpy, vp->cur[i]);
    XDestroyWindow(vp->app->dpy, vp->win);
    ed_free(vp);
}

int ed_vp_owns(ed_viewport *vp, Window w)
{
    return w == vp->win || (w != None && (w == ed_xw_ovl(vp->be) ||
                                          w == ed_xw_glwin(vp->be)));
}

Window ed_vp_window(ed_viewport *vp)
{
    return vp->win;
}

/* How long a new size must hold before the picture is drawn for it.
   A window manager sends a size for each step of a drag; a frame for
   each of them only makes the drag lag. */
#define SETTLE_MS 180

static void settled(XtPointer client, XtIntervalId *id)
{
    ed_viewport *vp = (ed_viewport *)client;
    int w, h;

    ED_UNUSED(id);
    vp->settle = 0;
    da_size(vp, &w, &h);
    if (w == vp->w && h == vp->h) {
        if (vp->be->stale) {        /* exposures held back meanwhile */
            vp->be->stale = 0;
            vp->seen = 0;
            vp->need_full = 1;
            request_full(vp);
        }
        return;
    }
    vp->w = w;
    vp->h = h;
    vp->be->resize(vp->be, w, h);
    vp->be->stale = 0;
    tool_refresh(vp);
    render(vp, 0, 0);
}

/* The window follows the drawing area at once; the backend, which
   keeps the old picture meanwhile, once the size holds. */
void ed_vp_resize(ed_viewport *vp)
{
    int w, h;

    da_size(vp, &w, &h);
    XResizeWindow(vp->app->dpy, vp->win, (unsigned int)w, (unsigned int)h);
    if (vp->settle != 0)
        XtRemoveTimeOut(vp->settle);
    vp->settle = 0;
    if (w == vp->w && h == vp->h)
        return;
    vp->settle = XtAppAddTimeOut(vp->app->ctx, SETTLE_MS, settled,
                                 (XtPointer)vp);
}

/* ---- mouse --------------------------------------------------------- */

static void start_nav(ed_viewport *vp, XButtonEvent *be, int mode)
{
    vp->anim = 0;
    set_spin(vp, 0);
    vp->pend = vp->cam;
    vp->pend_ok = 1;
    vp->nav_btn = (int)be->button;
    vp->lx = vp->px = be->x;
    vp->ly = vp->py = be->y;
    vp->fps_t0 = 0.0;
    vp->nav = mode;
    vp->nav_shift = 0;
    if (mode == NAV_ZOOM)
        vp->pivot = pick(vp, be->x, be->y);
    if (mode == NAV_PAN)
        vp->pan_d = grab_depth(vp, be->x, be->y);
    if (mode != NAV_ZWIN)
        overlay_only(vp);       /* the tool's feedback goes while moving */
}

/* The right button: the tool lets go; what is under the pointer is
   selected unless it already is; the context menu comes on the release
   (its pointer grab then has a current time). */
static void context(ed_viewport *vp, XButtonEvent *be)
{
    ed_model *m = &vp->app->model;
    ed_hit h;
    int k;

    ed_vp_cancel(vp);
    tool_ctx(vp);
    if (!vp->app->no_sects && m->as == &m->s &&
        ed_pick_sect(vp->tc.cam, m->as, m->sets, m->nsets, (double)be->x,
                     (double)be->y, APERTURE, &h)) {
        if (!ed_md_sel(m, ED_SK_SECT, h.h))
            ed_md_sel_set(m, ED_SK_SECT, h.h, ED_SEL_SET);
    } else if (ed_pick_dim(vp->tc.cam, m->as, (double)be->x, (double)be->y,
                           APERTURE, &h)) {
        if (!ed_md_sel(m, ED_SK_DIM, h.h))
            ed_md_sel_set(m, ED_SK_DIM, h.h, ED_SEL_SET);
    } else if (ed_pick_any(vp->tc.cam, m->as, m->sets, m->nsets,
                           (double)be->x, (double)be->y, APERTURE,
                           vp->app->show_hidden ? ED_PICK_HIDDEN : 0,
                           &h)) {
        k = h.kind == ED_HIT_EDGE ? ED_SK_EDGE : h.kind == ED_HIT_FACE ?
            ED_SK_FACE : h.kind == ED_HIT_GUIDE ? ED_SK_GUIDE : ED_SK_INST;
        if (!ed_md_sel(m, k, h.h))
            ed_md_sel_set(m, k, h.h, ED_SEL_SET);
    }
    sync(vp);
    vp->ctx_down = (int)be->button;
}

/* the same buttons with Shift added (or taken away) do mode: then Shift
   switches between orbit and pan mid-drag, as in SketchUp */
static int shift_twin(ed_viewport *vp, XButtonEvent *be, int mode)
{
    int act = ed_keys_button(vp->app, be->button, be->state ^ ShiftMask);

    return act >= 0 && ed_bind_mouse_action(act) == mode;
}

static void press(ed_viewport *vp, XButtonEvent *be)
{
    unsigned int b = be->button, st = be->state;
    int act, ma, dbl, tn;
    Time multi = (Time)XtGetMultiClickTime(vp->app->dpy);
    ed_camera c;

    /* what the key map has the button do (keys.c); the left button
       alone, or with Shift or Ctrl, is the tool's */
    act = ed_keys_button(vp->app, b, st);
    ma = act >= 0 ? ed_bind_mouse_action(act) : -1;
    if (ma == ED_MA_WHEEL_IN || ma == ED_MA_WHEEL_OUT) {
        zoom_step(vp, be->x, be->y, ma == ED_MA_WHEEL_IN ? WHEEL_STEP
                                                         : 1.0 / WHEEL_STEP);
        return;
    }
    if (vp->nav != NAV_NONE || vp->tool_down)
        return;                                 /* one drag at a time */
    if (ma == ED_MA_CONTEXT) {
        context(vp, be);
        return;
    }
    if (act >= 0 && ma < 0) {
        ed_keys_run(vp->app, act);
        return;
    }
    if (ma == ED_MA_ORBIT) {
        /* a double click re-centers on the point */
        dbl = be->time - vp->ob_time < multi &&
              abs(be->x - vp->ob_x) <= 4 && abs(be->y - vp->ob_y) <= 4;
        vp->ob_time = be->time;
        vp->ob_x = be->x;
        vp->ob_y = be->y;
        if (dbl) {
            vp->ob_time = 0;
            c = vp->cam;
            ed_nav_recenter(&c, pick(vp, be->x, be->y));
            go_to(vp, &c, 1);
            return;
        }
    }
    if (ma == ED_MA_ORBIT || ma == ED_MA_PAN || ma == ED_MA_ZOOM) {
        start_nav(vp, be, ma == ED_MA_PAN ? NAV_PAN :
                          ma == ED_MA_ZOOM ? NAV_ZOOM : NAV_ORBIT);
        vp->nav_shift =
            (ma == ED_MA_ORBIT && shift_twin(vp, be, ED_MA_PAN)) ||
            (ma == ED_MA_PAN && shift_twin(vp, be, ED_MA_ORBIT));
        return;
    }
    if (b != Button1)
        return;

    /* the left button */
    if (vp->zwin) {
        start_nav(vp, be, NAV_ZWIN);
        return;
    }
    tn = vp->app->tool != NULL ? vp->app->tool->nav : ED_TN_NONE;
    if (tn != ED_TN_NONE) {
        start_nav(vp, be, tn == ED_TN_PAN ? NAV_PAN :
                          tn == ED_TN_ZOOM ? NAV_ZOOM :
                          (st & ShiftMask) ? NAV_PAN : NAV_ORBIT);
        /* the Pan and Zoom tools stay what they are; the Orbit tool pans
           with Shift, as the orbit button does */
        vp->nav_shift = tn == ED_TN_ORBIT;
        return;
    }
    if (be->time - vp->lt < multi && abs(be->x - vp->lcx) <= 4 &&
        abs(be->y - vp->lcy) <= 4 && vp->clicks < 3)
        vp->clicks++;
    else
        vp->clicks = 1;
    vp->lt = be->time;
    vp->lcx = be->x;
    vp->lcy = be->y;
    vp->tool_down = 1;
    set_spin(vp, 0);
    tool_event(vp, ED_TE_PRESS, be->x, be->y, st, vp->clicks);
}

static void motion(ed_viewport *vp, XEvent *ev)
{
    XEvent next;
    int x, y;

    /* motion compression: only the newest position matters */
    while (XCheckTypedWindowEvent(vp->app->dpy, vp->win, MotionNotify,
                                  &next))
        *ev = next;
    x = ev->xmotion.x;
    y = ev->xmotion.y;

    if (vp->nav == NAV_NONE) {
        if (!vp->spinning && !vp->anim)
            tool_event(vp, ED_TE_MOTION, x, y, ev->xmotion.state, 0);
        return;
    }
    if (x == vp->lx && y == vp->ly)
        return;

    if (vp->nav == NAV_ZWIN) {
        ed_oitem *o = &vp->zrect;

        memset(o, 0, sizeof *o);
        o->kind = ED_OV_RECT;
        o->x0 = vp->px;
        o->y0 = vp->py;
        o->x1 = x;
        o->y1 = y;
        /* blue: black dashes vanish in a dense model */
        o->color = ED_COL_SELECT;
        o->dash = ED_DASH_SOLID;
        vp->nov = 1;
        overlay_only(vp);
        vp->lx = x;
        vp->ly = y;
        return;
    }

    if (vp->pend_ok) {
        push_hist(vp, &vp->pend);
        vp->pend_ok = 0;
    }
    /* Shift switches orbit to pan and back mid-drag, as in SketchUp; not
       a drag of the Pan tool */
    if (vp->nav_shift && (vp->nav == NAV_ORBIT || vp->nav == NAV_PAN)) {
        if (vp->nav == NAV_ORBIT && (ev->xmotion.state & ShiftMask))
            vp->pan_d = grab_depth(vp, x, y);
        vp->nav = (ev->xmotion.state & ShiftMask) ? NAV_PAN : NAV_ORBIT;
    }

    switch (vp->nav) {
    case NAV_ORBIT:
        ed_cam_orbit(&vp->cam, -(x - vp->lx) * ORBIT_RATE,
                     (y - vp->ly) * ORBIT_RATE);
        break;
    case NAV_PAN:
        ed_cam_update(&vp->cam, vp->w, vp->h);
        ed_nav_pan_at(&vp->cam, (double)(x - vp->lx),
                      (double)(y - vp->ly), vp->pan_d);
        break;
    case NAV_ZOOM:
        ed_cam_update(&vp->cam, vp->w, vp->h);
        ed_nav_zoom_about(&vp->cam, vp->pivot,
                          exp((y - vp->ly) * ZOOM_RATE));
        break;
    }
    vp->lx = x;
    vp->ly = y;
    if (vp->nav == NAV_ORBIT || !slide_view(vp))
        moving(vp, next_lod(vp));
    count_frame(vp);
}

static void release(ed_viewport *vp, XButtonEvent *be)
{
    ed_camera c;

    if ((int)be->button == vp->ctx_down) {
        vp->ctx_down = 0;
        ed_ctx_menu(vp->app, (XEvent *)be);
        return;
    }
    if (vp->tool_down && be->button == Button1 && vp->nav == NAV_NONE) {
        vp->tool_down = 0;
        tool_event(vp, ED_TE_RELEASE, be->x, be->y, be->state, vp->clicks);
        return;
    }
    if ((int)be->button != vp->nav_btn)
        return;
    if (vp->nav == NAV_ZWIN) {
        vp->nov = 0;
        vp->nav = NAV_NONE;
        if (abs(be->x - vp->px) > 2 && abs(be->y - vp->py) > 2) {
            vp->zwin = 0;
            c = vp->cam;
            ed_cam_update(&c, vp->w, vp->h);
            ed_nav_zoom_window(&c, (double)vp->px, (double)vp->py,
                               (double)be->x, (double)be->y);
            overlay_only(vp);
            go_to(vp, &c, 1);
        } else {
            overlay_only(vp);           /* a click: stay armed */
        }
    }
    vp->nav = NAV_NONE;
    vp->nav_btn = 0;
    vp->pend_ok = 0;
    vp->fps_t0 = 0.0;
    if (!vp->spinning)
        hint_idle(vp);
    if (!vp->anim) {
        tool_refresh(vp);
        overlay_only(vp);
    }
    request_full(vp);
}

void ed_vp_event(ed_viewport *vp, XEvent *ev)
{
    switch (ev->type) {
    case Expose:
        if (ev->xexpose.window == ed_xw_ovl(vp->be)) {
            ed_xw_ovl_expose(vp->be, ev->xexpose.x, ev->xexpose.y,
                             ev->xexpose.width, ev->xexpose.height);
            break;
        }
        /* the viewport window's, or that of OpenGL's window on it */
        vp->be->expose(vp->be, ev->xexpose.x, ev->xexpose.y,
                       ev->xexpose.width, ev->xexpose.height);
        if (vp->be->stale && vp->settle == 0) {
            vp->be->stale = 0;      /* a frame again, when idle */
            vp->seen = 0;
            vp->need_full = 1;
            request_full(vp);
        }
        break;
    case ButtonPress:
        press(vp, &ev->xbutton);
        break;
    case MotionNotify:
        motion(vp, ev);
        break;
    case ButtonRelease:
        release(vp, &ev->xbutton);
        break;
    case LeaveNotify:
        /* (into a window on the viewport, OpenGL's or the overlays', is
           not out of it) */
        if (ev->xcrossing.detail != NotifyInferior &&
            vp->nav == NAV_NONE && !vp->tool_down)
            tool_event(vp, ED_TE_LEAVE, 0, 0, 0, 0);
        break;
    }
}

/* ---- the 3D mouse --------------------------------------------------- */

/* Blender's pan speed for 1.0: pixels a second (NDOF_PIXELS_PER_SECOND) */
#define NDOF_PX 600.0

/* Rotate the camera about p: yaw about blue, pitch about its right. */
static void orbit_about(ed_viewport *vp, ed_v3 p, double dyaw, double dpitch)
{
    ed_camera *c = &vp->cam;
    double p0 = c->pitch;
    ed_v3 right;
    ed_m4 m;

    ed_cam_update(c, vp->w, vp->h);
    right = c->right;
    ed_cam_orbit(c, 0.0, dpitch);
    dpitch = c->pitch - p0;             /* less at the top or bottom */
    if (dpitch != 0.0) {
        /* a turn of -angle about right raises the eye (camera.c) */
        ed_m4_rotate(&m, right, -dpitch);
        c->target = ed_v3_add(p, ed_m4_point(&m, ed_v3_sub(c->target, p)));
    }
    if (dyaw != 0.0) {
        ed_cam_orbit(c, dyaw, 0.0);
        ed_m4_rotate(&m, ed_v3_make(0.0, 0.0, 1.0), dyaw);
        c->target = ed_v3_add(p, ed_m4_point(&m, ed_v3_sub(c->target, p)));
    }
    ed_cam_update(c, vp->w, vp->h);
}

/* What the cap orbits about, as Blender's "Auto" orbit center: the
   model's middle when all of it is in view, else what is in the middle
   of the view; else the target, as the Orbit tool. */
static void ndof_pivot(ed_viewport *vp)
{
    ed_camera *c = &vp->cam;
    ed_box b;
    ed_v3 p;
    double sx, sy;
    int i, in = 1;

    vp->ndof_piv = 0;
    if (!vp->app->m3d.center || vp->app->m3d.fly)
        return;
    if (vp->dirty)
        snapshot(vp);
    ed_cam_update(c, vp->w, vp->h);
    ed_box_clear(&b);
    for (i = 0; i < vp->ms.mesh.nv; i++)
        ed_box_add(&b, vp->ms.mesh.v[i]);
    if (b.empty)
        return;
    for (i = 0; i < 8 && in; i++) {
        p = ed_v3_make(i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y,
                       i & 4 ? b.hi.z : b.lo.z);
        if (!ed_cam_project(c, p, &sx, &sy) || sx < 0.0 || sy < 0.0 ||
            sx > vp->w || sy > vp->h)
            in = 0;
    }
    if (in) {
        vp->piv = ed_box_center(&b);
        vp->ndof_piv = 1;
    } else if (ed_nav_pick(c, vp->ms.mesh.v, vp->ms.mesh.e, vp->ms.mesh.ne,
                           vp->w / 2.0, vp->h / 2.0,
                           ED_MIN(vp->w, vp->h) / 8.0, &p) == 1) {
        vp->piv = p;
        vp->ndof_piv = 1;
    }
}

/* dt seconds of the cap's state (motion keeps coming while it is off
   center), as Blender's view3d.ndof_orbit_zoom
   (Object) and its Fly mode with the horizon locked (etchdown's camera
   keeps blue up): view3d_navigate_view_ndof.cc */
static void ndof_step(ed_viewport *vp, double dt)
{
    const ed_m3d *s = &vp->app->m3d;
    ed_camera *c = &vp->cam;
    double t[3], r[3], v, big = 0.0, sg = s->fly ? 1.0 : -1.0, k;
    ed_v3 eye, mv;
    int i, j = 0, ctrl, shift;

    for (i = 0; i < 3; i++) {
        t[i] = vp->nt[i];
        r[i] = vp->nr[i];
    }
    if (s->dominant) {                  /* the strongest axis alone */
        for (i = 0; i < 6; i++) {
            v = fabs(i < 3 ? t[i] : r[i - 3]);
            if (v > big) {
                big = v;
                j = i;
            }
        }
        for (i = 0; i < 6; i++)
            if (i != j) {
                if (i < 3)
                    t[i] = 0.0;
                else
                    r[i - 3] = 0.0;
            }
    }
    if (s->zoom_up) {                   /* Blender's NDOF_SWAP_YZ_AXIS */
        v = t[1];
        t[1] = -t[2];
        t[2] = v;
        v = r[1];
        r[1] = -r[2];
        r[2] = v;
    }
    for (i = 0; i < 3; i++) {
        if (s->inv & (1 << i))
            t[i] = -t[i];
        if (s->inv & (8 << i))
            r[i] = -r[i];
        t[i] *= sg * s->tsens;          /* Object mode moves the model */
        r[i] *= sg * s->rsens;
    }
    /* Blender's keys: Ctrl orbits only, Shift pans and zooms only */
    ctrl = s->ctrl || (vp->mods & ControlMask);
    shift = s->shift || (vp->mods & ShiftMask);
    if (s->lock_pan || (ctrl && !shift))
        t[0] = t[1] = t[2] = 0.0;
    if (s->lock_rot || (shift && !ctrl))
        r[0] = r[1] = r[2] = 0.0;

    if (!s->fly) {
        if (r[0] != 0.0 || r[1] != 0.0) {
            if (vp->ndof_piv)
                orbit_about(vp, vp->piv, -dt * r[1], dt * r[0]);
            else
                ed_cam_orbit(c, -dt * r[1], dt * r[0]);
        }
        ed_cam_update(c, vp->w, vp->h);
        if (t[2] != 0.0)
            ed_nav_zoom_about(c, vp->ndof_piv ? vp->piv : c->target,
                              exp(dt * t[2]));
        if (t[0] != 0.0 || t[1] != 0.0)
            ed_nav_pan(c, -NDOF_PX * dt * t[0], NDOF_PX * dt * t[1]);
    } else {
        /* the camera turns about the eye and moves as the cap */
        ed_cam_update(c, vp->w, vp->h);
        eye = c->eye;
        ed_cam_orbit(c, -dt * r[1], dt * r[0]);
        ed_cam_update(c, vp->w, vp->h);
        c->target = ed_v3_add(eye, ed_v3_scale(c->fwd, c->dist));
        ed_cam_update(c, vp->w, vp->h);
        k = NDOF_PX * dt / c->scale;
        mv = ed_v3_add(ed_v3_scale(c->right, t[0] * k),
                       ed_v3_scale(c->up, t[1] * k));
        mv = ed_v3_sub(mv, ed_v3_scale(c->fwd, t[2] * k));
        c->target = ed_v3_add(c->target, mv);
        ed_cam_update(c, vp->w, vp->h);
    }
}

void ed_vp_ndof(ed_viewport *vp, const double t[3], const double r[3])
{
    const ed_m3d *s = &vp->app->m3d;
    Window rw, cw;
    int i, rest = 1, rx, ry, wx, wy;
    unsigned int mask = 0;

    for (i = 0; i < 3; i++) {
        vp->nt[i] = t[i];
        vp->nr[i] = r[i];
        if (fabs(t[i]) > s->dead || fabs(r[i]) > s->dead)
            rest = 0;
    }
    vp->ndof_t = ed_time_ms();
    if (!rest && !vp->ndof_live) {
        /* as Blender: only the window with the focus moves, and only
           from rest */
        if (vp->nav != NAV_NONE || !ed_m3d_focused(vp->app))
            return;
        vp->anim = 0;
        set_spin(vp, 0);
        vp->pend = vp->cam;
        vp->fps_t0 = 0.0;
        if (XQueryPointer(vp->app->dpy, vp->win, &rw, &cw, &rx, &ry, &wx,
                          &wy, &mask))
            vp->mods = mask;
        else
            vp->mods = 0;
        ndof_pivot(vp);
        vp->ndof_live = 1;
        vp->last_t = ed_time_ms();
        arm(vp);
    } else if (rest && vp->ndof_live) {
        ndof_stop(vp);
    }
}

/* At rest: back in the history, and a whole frame. */
static void ndof_stop(ed_viewport *vp)
{
    vp->ndof_live = 0;
    if (!ed_cam_same(&vp->pend, &vp->cam))
        push_hist(vp, &vp->pend);
    vp->fps_t0 = 0.0;
    hint_idle(vp);
    tool_refresh(vp);
    overlay_only(vp);
    request_full(vp);
}

/* The viewport and how it is drawn, in lines, for Debug > Graphics
   Info. */
void ed_vp_gfx_info(ed_viewport *vp, ed_sbuf *sb)
{
    static const char *const lib[3] = {
        "OpenGL or IRIS GL", "PHIGS", "PEX"
    };
    static const char row[] = "  %-24s ";
    int i;

    ed_sb_add(sb, "Viewport\n");
    ed_sb_printf(sb, row, "Size");
    ed_sb_printf(sb, "%d x %d\n", vp->w, vp->h);
    ed_sb_printf(sb, row, "Colors");
    ed_sb_printf(sb, "%s, %d cells, %d nearest, sky %s\n",
                 vp->pal.mono ? "mono" : "color", vp->pal.ncells,
                 vp->pal.nearest, vp->pal.nsky ? "gradient" : "flat");
    for (i = 0; i < 3; i++) {
        ed_sb_printf(sb, row, lib[i]);
        if (vp->hw_why[i][0] == '\0')
            ed_sb_add(sb, "in use\n");
        else
            ed_sb_printf(sb, "not in use: %s\n", vp->hw_why[i]);
    }
    ed_sb_add(sb, "\n");
    ed_xw_info(vp->be, sb);
}
