/*
 * r_igl.c - the model layer drawn by IRIS GL (see r_ogl.h): the same
 * calls as r_ogl.c, for IRIX 4 and 5, where SGI's boards draw IRIS GL
 * in an X window (the "mixed model": GLXgetconfig, GLXlink), and for
 * IBM's GL 3.2 on AIX (winX(); 3D boards only: GTO, Gt4, GXT500,
 * GXT800, GXT1000, ...).  Built with ED_HAVE_IGL in place of
 * ED_HAVE_OGL.
 *
 * As r_ogl.c: the view and projection (glview.c) map the world to clip
 * space; the faces, culled and colored as r_soft.c colors them, go into
 * the back buffer of the window, which is IRIS GL's alone (X never
 * draws in it), and end() shows it.  IRIS GL has no polygon offset, so
 * the faces get the far part of the depth range and the lines and dots
 * the near part (lsetdepth): an edge is a little nearer than its faces.
 * That constant part is too little from close in, where an edge in a
 * corner loses to the face that comes nearer from it: so each face is
 * also drawn behind its place by its slope, as PEX's (glview.h, "a
 * frame of PEX or PHIGS"), and its object is for one view only.
 * It has no tessellator: a face with holes or not convex is cut into
 * triangles (ed_g_tri).
 *
 * Display lists as r_ogl.c's, in IRIS GL objects: the model's faces
 * and edges go into an object the second frame they come unchanged;
 * IRIS GL culls the sides turned away and lights the faces.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#if defined(ED_HAVE_OGL) && defined(ED_HAVE_IGL)
#define ED_GL2_AS 2             /* both: these are ed_o2_... (r_gl2.h) */
#include "render/r_gl2.h"
#endif
#include "render/r_ogl.h"

#ifdef ED_HAVE_IGL

#if defined(OC_AIX3) || defined(OC_AIX4)
#define IBM_GL                  /* IBM's GL 3.2: see link_win() */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#endif

#include "geom/gops.h"
#include "render/r_soft.h"
#include "render/glview.h"
#include "render/overlay.h"
/* last: gl.h has names (RED, Boolean, ...) ours must not meet */
#include <gl/gl.h>
#ifndef IBM_GL
#include <gl/glws.h>
#endif
#ifndef PATTERN_16
#define PATTERN_16 16           /* (IBM's gl.h: the size only) */
#endif

/* IRIS GL loaded at run time (dl_igl.h): from here on each of its
   names is a pointer, good once bound() said yes. */
#ifdef ED_DL
#define DL_IGL
#include "render/dl_igl.h"

static int bound(char *why, size_t n)
{
    static int state;           /* 1: loaded, -1: it can't be */
    static char err[200];

    if (state == 0)
        state = ed_dl_bind(dl_ig_libs, dl_ig_names, dl_ig_offs, &dl_ig,
                           err, sizeof err) ? 1 : -1;
    if (state < 0 && why != NULL)
        ed_strlcpy(why, err, n);
    return state > 0;
}

int ed_og_load(char *why, size_t n)
{
    return bound(why, n);
}

int ed_og_there(void)
{
    return ed_dl_there(dl_ig_libs);
}
#else

int ed_og_load(char *why, size_t n)
{
    ED_UNUSED(why);
    ED_UNUSED(n);
    return 1;                   /* linked with it */
}

int ed_og_there(void)
{
    return 1;
}
#endif

void ed_og_prefer(int iris)
{
    ED_UNUSED(iris);
}

#define CHUNK  1024             /* edges between polls */
#define ZPART  4096             /* depth kept between lines and faces:
                                   this part of the depth range */
#define MAXV   255              /* corners of one polygon, at most */
/* how far back a face is drawn (ed_gv_push_by) */
#define PUSH(g, pb, pl, k0, off0) \
    ed_gv_push_by(&(g)->fr, ED_GV_GSLOPE, pl, (pb)->v, (pb)->idx + (off0), \
                  (pb)->llen[k0])

enum { IDLE, BEGUN, DRAWING };
enum { PAT_DOTS = 1, PAT_CHECK = 2 };          /* defpattern() */
/* deflinestyle(): the model's lines, then the overlays' */
enum { LS_DOT = 1, LS_DASH = 2, LS_OV_DOT = 3, LS_OV_LONG = 4,
       LS_OV_SHORT = 5 };
enum { MAT_PLAIN = 1, MAT_FADED = 2 };         /* lmdef() */
enum { L_FACES, L_EDGES, NLIST };              /* the objects */

struct ed_ogl {
    Display         *dpy;
    Window           win;
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is inside a solid: no culling */
    ed_gvframe       fr;        /* the depths, from what shows */
    double           push;      /* points() moves the corners this far
                                   back (PUSH) */
    double           view[32];  /* this frame's projection and view */
    double           fview[32]; /* ... L_FACES's */
    double           sview[32]; /* ... fseen's */
    int              soft;
    int              w, h;      /* the GL viewport */
    long             zmin, zmax, zoff;
    ed_v3           *pt;        /* one polygon's corners */
    unsigned long   *pc;        /* ... their colors (cpack) */
    int             *tri;       /* ... its triangles */
    int              cappt;
    char             name[96];
    long             gid;       /* (IBM) the GL window */
    /* display lists (objects), as r_ogl.c's */
    Object           obj[NLIST];    /* 0: none */
    int              uselist;   /* 0 never, 1 a key seen twice, 2 at once */
    unsigned long    fkey, fsky, fseen, ekey, eseen;
    int              fstyle;
    int              flip;      /* L_FACES has its faces turned over */
};

/* (IBM's loadmatrix() takes no const, SGI's takes one: through void *) */
static Matrix ident = {
    { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }
};

#ifndef IBM_GL

/* The visual and colormap IRIS GL draws in on screen scr: RGB, double
   buffered, the deepest depth buffer.  Asked once (GLXgetconfig's
   array is the library's); NULL: none. */
static GLXconfig *config(Display *dpy, int scr)
{
    static GLXconfig *cf;
    static int asked;
    GLXconfig want[4];

    if (asked)
        return cf;
    asked = 1;
#ifdef DL_IGL
    if (!bound(NULL, 0))
        return NULL;
#endif
    want[0].buffer = GLX_NORMAL;
    want[0].mode = GLX_RGB;
    want[0].arg = TRUE;
    want[1].buffer = GLX_NORMAL;
    want[1].mode = GLX_DOUBLE;
    want[1].arg = TRUE;
    want[2].buffer = GLX_NORMAL;
    want[2].mode = GLX_ZSIZE;
    want[2].arg = GLX_NOCONFIG;
    want[3].buffer = 0;
    want[3].mode = 0;
    want[3].arg = 0;
    cf = GLXgetconfig(dpy, scr, want);
    return cf;
}

/* the normal planes' entry mode of cf, or NULL */
static GLXconfig *entry(GLXconfig *cf, int mode)
{
    for (; cf != NULL && cf->buffer != 0; cf++)
        if (cf->buffer == GLX_NORMAL && cf->mode == mode)
            return cf;
    return NULL;
}

static long arg(GLXconfig *cf, int mode)
{
    GLXconfig *e = entry(cf, mode);

    return e != NULL ? e->arg : 0;
}

/* 1: the board draws: not the Indy's XL (GL4DNP) nor the Indigo's
   Entry (GL4DLG), where the CPU does the depth buffer and the rest */
static int board_draws(const char *ver)
{
    return strncmp(ver, "GL4DNP", 6) != 0 && strncmp(ver, "GL4DLG", 6) != 0;
}

VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    GLXconfig *cf = config(dpy, scr);
    char ver[64];

    if (cf == NULL || !arg(cf, GLX_RGB) || !arg(cf, GLX_DOUBLE) ||
        arg(cf, GLX_ZSIZE) <= 0)
        return 0;
    if (hard) {
        memset(ver, 0, sizeof ver);
        gversion(ver);
        if (!board_draws(ver))
            return 0;
    }
    return (VisualID)arg(cf, GLX_VISUAL);
}

/* GL for window g->win, of visual vis: NULL, or why not */
static const char *link_win(ed_ogl *g, Visual *vis)
{
    XWindowAttributes wa;
    GLXconfig *cf, *we;

    if (!XGetWindowAttributes(g->dpy, g->win, &wa) ||
        (cf = config(g->dpy, XScreenNumberOfScreen(wa.screen))) == NULL ||
        (VisualID)arg(cf, GLX_VISUAL) != XVisualIDFromVisual(vis) ||
        (we = entry(cf, GLX_WINDOW)) == NULL)
        return "IRIS GL does not draw in this visual";
    we->arg = (int)g->win;
    if (GLXlink(g->dpy, cf) < 0)
        return "IRIS GL could not draw in the viewport";
    if (GLXwinset(g->dpy, g->win) < 0) {
        GLXunlink(g->dpy, g->win);
        return "IRIS GL could not draw in the viewport";
    }
    return NULL;
}

#else /* IBM_GL */

/* winX() a window of visual vis (depth d) on screen scr, RGB and
   double buffered, in display dpy's server: 1 if it works.  Where the
   board draws no GL (a 2D board, or the X server lacks -x abx), IBM's
   libgl says "1345-072" and ends the process, and in a virtual frame
   buffer (X -vfb) winX() never returns: so a child process asks, for
   at most PROBE_SECS seconds.  Asked once for each visual. */
#define PROBE_SECS 10

static int gl_works(Display *dpy, int scr, Visual *vis, int d)
{
    static VisualID asked;
    static int works;
    XSetWindowAttributes wa;
    Display *c;
    Window w;
    pid_t pid, r = 0;
    long gid;
    int st = 0, fd, i;

    if (asked == XVisualIDFromVisual(vis))
        return works;
    asked = XVisualIDFromVisual(vis);
    works = 0;
#ifdef DL_IGL
    if (!bound(NULL, 0))
        return 0;
#endif
    XSync(dpy, False);
    pid = fork();
    if (pid == 0) {
        fd = open("/dev/null", O_WRONLY);
        if (fd >= 0)
            dup2(fd, 2);
        c = XOpenDisplay(DisplayString(dpy));
        if (c == NULL)
            _exit(2);
        wa.colormap = XCreateColormap(c, RootWindow(c, scr), vis,
                                      AllocNone);
        wa.border_pixel = 0;
        wa.override_redirect = True;
        w = XCreateWindow(c, RootWindow(c, scr), 0, 0, 4, 4, 0, d,
                          InputOutput, vis, CWColormap | CWBorderPixel |
                          CWOverrideRedirect, &wa);
        XMapWindow(c, w);
        XSync(c, False);
        gid = winX(c, w);
        if (gid < 0)
            _exit(3);
        winset(gid);
        RGBmode();
        doublebuffer();
        gconfig();
        _exit(getgdesc(GD_BITS_NORM_DBL_RGB) > 0 &&
              getgdesc(GD_BITS_ZBUFFER) > 0 ? 0 : 4);
    }
    if (pid < 0)
        return 0;
    for (i = 0; i <= PROBE_SECS; i++) {
        if ((r = waitpid(pid, &st, WNOHANG)) == pid ||
            (r < 0 && errno != EINTR))
            break;
        if (i < PROBE_SECS)
            sleep(1);
    }
    if (r != pid) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
            ;
        return 0;
    }
    works = WIFEXITED(st) && WEXITSTATUS(st) == 0;
    return works;
}

/* IBM's GL draws RGB in a window of a 24-bit TrueColor visual.  (The
   GXT1000 wants DirectColor: not done.)  No GL call in this process
   yet: gversion() before the first GL window dumps core on the GTO
   (IBM's README). */
VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    XVisualInfo tmpl, *vi;
    VisualID id = 0;
    int n = 0;

    ED_UNUSED(hard);
    tmpl.screen = scr;
    tmpl.class = TrueColor;
    tmpl.depth = 24;
    vi = XGetVisualInfo(dpy, VisualScreenMask | VisualClassMask |
                        VisualDepthMask, &tmpl, &n);
    if (vi != NULL) {
        if (n > 0 && gl_works(dpy, scr, vi[0].visual, vi[0].depth))
            id = vi[0].visualid;
        XFree((char *)vi);
    }
    return id;
}

/* IBM's libgl has no GLXlink(): IBM gives it only as the source of a
   sample widget, which does this.  winX() makes the X window a GL
   window; gconfig() makes it RGB and double buffered. */
static const char *link_win(ed_ogl *g, Visual *vis)
{
    XWindowAttributes wa;

    if (vis->class != TrueColor)
        return "IBM GL draws only in a TrueColor visual";
    if (!XGetWindowAttributes(g->dpy, g->win, &wa) ||
        !gl_works(g->dpy, XScreenNumberOfScreen(wa.screen), vis, wa.depth))
        return "IBM GL does not draw here (no 3D board?)";
    XSync(g->dpy, False);
    g->gid = winX(g->dpy, g->win);
    if (g->gid < 0)
        return "IBM GL could not draw in the viewport";
    winset(g->gid);
    RGBmode();
    doublebuffer();
    gconfig();
    if (getgdesc(GD_BITS_NORM_DBL_RGB) <= 0 ||
        getgdesc(GD_BITS_ZBUFFER) <= 0)
        return "IBM GL has no RGB back buffer and depth buffer here";
    return NULL;
}

#endif /* IBM_GL */

/* IRIS GL's light as r_soft.c's, in the eye's space (ed_sw_light), on
   the colors c3f() gives (lmcolor LMC_AD): the light model's ambient
   light, ED_SW_AMBIENT of the color, and one light, the rest of it */
static void set_light(void)
{
    static float lm[] = {
        AMBIENT, 0.0f, 0.0f, 0.0f, LOCALVIEWER, 0.0f, TWOSIDE, 0.0f, LMNULL
    };
    static float lt[] = {
        LCOLOR, 0.0f, 0.0f, 0.0f, AMBIENT, 0.0f, 0.0f, 0.0f,
        POSITION, 0.0f, 0.0f, 1.0f, 0.0f, LMNULL
    };
    static float mt[] = {
        SPECULAR, 0.0f, 0.0f, 0.0f, EMISSION, 0.0f, 0.0f, 0.0f, LMNULL
    };
    double l[3];
    int i;

    ed_sw_light(l);
    l[2] = -l[2];       /* ed_gv_split()'s eye: z toward the eye */
    for (i = 1; i <= 3; i++) {
        lm[i] = (float)ED_SW_AMBIENT;
        lt[i] = (float)(1.0 - ED_SW_AMBIENT);
        lt[8 + i] = (float)l[i - 1];
    }
    lmdef(DEFLMODEL, 1, 0, lm);
    lmdef(DEFLIGHT, 1, 0, lt);
    lmdef(DEFMATERIAL, MAT_PLAIN, 0, mt);
    lmdef(DEFMATERIAL, MAT_FADED, 0, mt);
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis,
                   XFontStruct *font, char *why, size_t n)
{
    static unsigned short dots[16], check[16];
    char ver[64];
    const char *s;
    ed_ogl *g;
    int r;

    ED_UNUSED(font);            /* the overlays' texts: IRIS GL's own */
#ifdef DL_IGL
    if (!bound(why, n))
        return NULL;
#endif
    g = (ed_ogl *)ed_calloc(1, sizeof *g);
    g->dpy = dpy;
    g->win = win;
    if ((s = link_win(g, vis)) != NULL) {
        ed_strlcpy(why, s, n);
        ed_free(g);
        return NULL;
    }
    mmode(MVIEWING);
    zbuffer(TRUE);
    zfunction(ZF_LEQUAL);
    subpixel(TRUE);
    shademodel(FLAT);
    backbuffer(TRUE);
    frontbuffer(FALSE);
    g->zmin = getgdesc(GD_ZMIN);
    g->zmax = getgdesc(GD_ZMAX);
    g->zoff = (g->zmax - g->zmin) / ZPART;
    if (g->zoff < 1)
        g->zoff = 1;
    /* as r_soft.c's: dots at (0,0) and (2,2) of each 4 x 4 cell
       (selected faces), and a checkerboard (see-through) */
    for (r = 0; r < 16; r++) {
        dots[r] = (unsigned short)((r & 3) == 0 ? 0x8888
                                   : (r & 3) == 2 ? 0x2222 : 0x0000);
        check[r] = (unsigned short)((r & 1) ? 0x5555 : 0xAAAA);
    }
    /* through void *: SGI's gl.h takes unsigned short *, IBM's short * */
    defpattern(PAT_DOTS, PATTERN_16, (void *)dots);
    defpattern(PAT_CHECK, PATTERN_16, (void *)check);
    deflinestyle(LS_DOT, 0xAAAA);
    deflinestyle(LS_DASH, 0xF0F0);
    /* as overlay.c's dashes: 2 on 2 off, 12 on 4 off, 4 on 4 off */
    deflinestyle(LS_OV_DOT, 0x3333);
    deflinestyle(LS_OV_LONG, 0x0FFF);
    deflinestyle(LS_OV_SHORT, 0x0F0F);
    lsrepeat(1);
    set_light();
    lmbind(LMODEL, 1);
    s = getenv("ETCHDOWN_GLLIST");      /* (a test: 0 never, 1 at once) */
    g->uselist = s == NULL ? 1 : strcmp(s, "0") == 0 ? 0 : 2;
    for (r = 0; g->uselist > 0 && r < NLIST; r++)
        g->obj[r] = genobj();
    memset(ver, 0, sizeof ver);
    gversion(ver);
#ifdef IBM_GL
    g->soft = 0;                /* IBM's GL draws only on 3D boards */
    ed_snprintf(g->name, sizeof g->name, "IBM GL (%.40s)", ver);
#else
    g->soft = !board_draws(ver);
    ed_snprintf(g->name, sizeof g->name, "IRIS GL (%.40s)", ver);
#endif
    return g;
}

const char *ed_og_name(const ed_ogl *g)
{
    return g->name;
}

/* ---- Debug > Graphics Info ------------------------------------------ */

#define ROW "  %-24s "

/* What getgdesc() knows; each GL (SGI's by release, IBM's) names some
   of them.  -1: this one has no answer. */
void ed_og_info(ed_ogl *g, ed_sbuf *b)
{
    static const struct {
        long        what;
        const char *name;
    } d[] = {
#ifdef GD_XPMAX
        { GD_XPMAX, "Screen Width, Pixels" },
#endif
#ifdef GD_YPMAX
        { GD_YPMAX, "Screen Height, Pixels" },
#endif
#ifdef GD_XMMAX
        { GD_XMMAX, "Screen Width, mm" },
#endif
#ifdef GD_YMMAX
        { GD_YMMAX, "Screen Height, mm" },
#endif
#ifdef GD_NSCRNS
        { GD_NSCRNS, "Screens" },
#endif
#ifdef GD_BITS_NORM_SNG_RED
        { GD_BITS_NORM_SNG_RED, "Red Bits, One Buffer" },
#endif
#ifdef GD_BITS_NORM_SNG_GREEN
        { GD_BITS_NORM_SNG_GREEN, "Green Bits, One Buffer" },
#endif
#ifdef GD_BITS_NORM_SNG_BLUE
        { GD_BITS_NORM_SNG_BLUE, "Blue Bits, One Buffer" },
#endif
#ifdef GD_BITS_NORM_SNG_ALPHA
        { GD_BITS_NORM_SNG_ALPHA, "Alpha Bits, One Buffer" },
#endif
#ifdef GD_BITS_NORM_DBL_RED
        { GD_BITS_NORM_DBL_RED, "Red Bits, Two Buffers" },
#endif
#ifdef GD_BITS_NORM_DBL_GREEN
        { GD_BITS_NORM_DBL_GREEN, "Green Bits, Two Buffers" },
#endif
#ifdef GD_BITS_NORM_DBL_BLUE
        { GD_BITS_NORM_DBL_BLUE, "Blue Bits, Two Buffers" },
#endif
#ifdef GD_BITS_NORM_DBL_ALPHA
        { GD_BITS_NORM_DBL_ALPHA, "Alpha Bits, Two Buffers" },
#endif
#ifdef GD_BITS_NORM_DBL_RGB
        { GD_BITS_NORM_DBL_RGB, "RGB Bits, Two Buffers" },
#endif
#ifdef GD_BITS_NORM_SNG_CMODE
        { GD_BITS_NORM_SNG_CMODE, "Color Map Bits, One" },
#endif
#ifdef GD_BITS_NORM_DBL_CMODE
        { GD_BITS_NORM_DBL_CMODE, "Color Map Bits, Two" },
#endif
#ifdef GD_BITS_NORM_ZBUFFER
        { GD_BITS_NORM_ZBUFFER, "Depth Bits" },
#endif
#ifdef GD_BITS_ZBUFFER
        { GD_BITS_ZBUFFER, "Depth Bits" },
#endif
#ifdef GD_BITS_STENCIL
        { GD_BITS_STENCIL, "Stencil Bits" },
#endif
#ifdef GD_BITS_ACBUF
        { GD_BITS_ACBUF, "Accum Bits" },
#endif
#ifdef GD_BITS_ACBUF_HW
        { GD_BITS_ACBUF_HW, "Accum Bits, the Board's" },
#endif
#ifdef GD_BITS_OVER_SNG_CMODE
        { GD_BITS_OVER_SNG_CMODE, "Overlay Bits" },
#endif
#ifdef GD_BITS_UNDR_SNG_CMODE
        { GD_BITS_UNDR_SNG_CMODE, "Underlay Bits" },
#endif
#ifdef GD_BITS_PUP_SNG_CMODE
        { GD_BITS_PUP_SNG_CMODE, "Pop-up Bits" },
#endif
#ifdef GD_BITS_CURSOR
        { GD_BITS_CURSOR, "Cursor Bits" },
#endif
#ifdef GD_OVERUNDER_SHARED
        { GD_OVERUNDER_SHARED, "Overlay, Underlay Shared" },
#endif
#ifdef GD_STEREO
        { GD_STEREO, "Stereo" },
#endif
#ifdef GD_MULTISAMPLE
        { GD_MULTISAMPLE, "Multisample" },
#endif
#ifdef GD_DITHER
        { GD_DITHER, "Dither" },
#endif
#ifdef GD_BLEND
        { GD_BLEND, "Blending" },
#endif
#ifdef GD_AFUNCTION
        { GD_AFUNCTION, "Alpha Function" },
#endif
#ifdef GD_LOGICOP
        { GD_LOGICOP, "Logic Operations" },
#endif
#ifdef GD_TEXTURE
        { GD_TEXTURE, "Textures" },
#endif
#ifdef GD_TEXTURE_PERSP
        { GD_TEXTURE_PERSP, "Textures in Perspective" },
#endif
#ifdef GD_FOGVERTEX
        { GD_FOGVERTEX, "Fog by Vertex" },
#endif
#ifdef GD_FOGPIXEL
        { GD_FOGPIXEL, "Fog by Pixel" },
#endif
#ifdef GD_LIGHTING_TWOSIDE
        { GD_LIGHTING_TWOSIDE, "Two-sided Lighting" },
#endif
#ifdef GD_POLYMODE
        { GD_POLYMODE, "Polygon Modes" },
#endif
#ifdef GD_POLYSMOOTH
        { GD_POLYSMOOTH, "Smooth Polygons" },
#endif
#ifdef GD_LINESMOOTH_RGB
        { GD_LINESMOOTH_RGB, "Smooth Lines" },
#endif
#ifdef GD_PNTSMOOTH_RGB
        { GD_PNTSMOOTH_RGB, "Smooth Points" },
#endif
#ifdef GD_SUBPIXEL_POLY
        { GD_SUBPIXEL_POLY, "Subpixel Polygons" },
#endif
#ifdef GD_SUBPIXEL_LINE
        { GD_SUBPIXEL_LINE, "Subpixel Lines" },
#endif
#ifdef GD_SUBPIXEL_PNT
        { GD_SUBPIXEL_PNT, "Subpixel Points" },
#endif
#ifdef GD_CLIPPLANES
        { GD_CLIPPLANES, "Clip Planes" },
#endif
#ifdef GD_NVERTEX_POLY
        { GD_NVERTEX_POLY, "Max Polygon Corners" },
#endif
#ifdef GD_PATSIZE_64
        { GD_PATSIZE_64, "64 x 64 Patterns" },
#endif
#ifdef GD_ZDRAW_GEOM
        { GD_ZDRAW_GEOM, "Draws into Depth Buffer" },
#endif
#ifdef GD_ZDRAW_PIXELS
        { GD_ZDRAW_PIXELS, "Pixels into Depth Buffer" },
#endif
#ifdef GD_READSOURCE_ZBUFFER
        { GD_READSOURCE_ZBUFFER, "Reads the Depth Buffer" },
#endif
#ifdef GD_NMMAPS
        { GD_NMMAPS, "Color Maps" },
#endif
#ifdef GD_MUXPIPES
        { GD_MUXPIPES, "Pipes" },
#endif
#ifdef GD_TIMERHZ
        { GD_TIMERHZ, "Timer, Hz" },
#endif
#ifdef GD_WSYS
        { GD_WSYS, "Window System" },
#endif
#ifdef GD_SCRNTYPE
        { GD_SCRNTYPE, "Screen Type" },
#endif
#ifdef GD_DBBOX
        { GD_DBBOX, "Dial and Button Box" },
#endif
#ifdef GD_FRAMEGRABBER
        { GD_FRAMEGRABBER, "Frame Grabber" },
#endif
        { GD_ZMIN, "Depth, Nearest" },
        { GD_ZMAX, "Depth, Farthest" }
    };
    char ver[64];
    long v;
    int i;

    memset(ver, 0, sizeof ver);
    gversion(ver);
#ifdef IBM_GL
    ed_sb_add(b, "IBM GL\n");
#else
    ed_sb_add(b, "IRIS GL\n");
#endif
    ed_sb_printf(b, ROW "%.60s\n", "GL Version", ver);
    ed_sb_printf(b, ROW "0x%lx, %d x %d\n", "Window",
                 (unsigned long)g->win, g->w, g->h);
    for (i = 0; i < (int)(sizeof d / sizeof d[0]); i++) {
        v = getgdesc(d[i].what);
        if (v == -1)
            ed_sb_printf(b, ROW "-\n", d[i].name);
        else
            ed_sb_printf(b, ROW "%ld\n", d[i].name, v);
    }
    ed_sb_add(b, "  EtchDown's use of it\n");
    ed_sb_printf(b, ROW "%s\n", "Drawn by",
                 g->soft ? "the CPU (no 3D on this board)" : "the board");
    ed_sb_printf(b, ROW "%s\n", "Objects (Display Lists)",
                 g->uselist > 0 && g->obj[0] != 0 ? "Yes" : "No");
    ed_sb_printf(b, ROW "%s\n", "Lines over Faces",
                 "two depth ranges, faces moved back");
}

int ed_og_soft(const ed_ogl *g)
{
    return g->soft;
}

void ed_og_colors(ed_ogl *g, ed_paint_fn fn, void *ctx)
{
    ED_UNUSED(g);
    ED_UNUSED(fn);
    ED_UNUSED(ctx);
}

int ed_og_paints(const ed_ogl *g)
{
    ED_UNUSED(g);
    return 0;
}

int ed_og_quick(ed_ogl *g, const ed_camera *c, const ed_pbatch *pb)
{
    ED_UNUSED(g);
    ED_UNUSED(c);
    ED_UNUSED(pb);
    return 0;
}

void ed_og_close(ed_ogl *g)
{
    int i;

    if (g == NULL)
        return;
    for (i = 0; i < NLIST; i++)
        if (g->obj[i] != 0)
            delobj(g->obj[i]);
#ifndef IBM_GL
    GLXunlink(g->dpy, g->win);  /* (IBM's goes with the X window) */
#endif
    ed_gv_frame_free(&g->fr);
    ed_free(g->pt);
    ed_free(g->pc);
    ed_free(g->tri);
    ed_free(g);
}

/* ---- the view ------------------------------------------------------ */

/* 0xRRGGBB as cpack() takes it: 0xBBGGRR */
static unsigned long abgr(unsigned long rgb)
{
    return ((rgb & 0xFFUL) << 16) | (rgb & 0xFF00UL) |
           ((rgb >> 16) & 0xFFUL);
}

/* Start the 3D part, with a depth range that fits the first faces (pb,
   or NULL for none): from what shows of them only (ed_gv_frame(), as
   r_ogl.c). */
static void start(ed_ogl *g, const ed_pbatch *pb)
{
    double nz, fz, p[16], v[16];
    Matrix m;
    int i;

    g->among = ed_gv_frame(&g->fr, g->cam, pb, &nz, &fz);
    /* the view in MVIEWING: lighting is done in the eye's space */
    ed_gv_split(g->cam, nz, fz, p, v);
    p[1] = -p[1];               /* y up again: the frame is shown */
    p[5] = -p[5];
    p[9] = -p[9];
    p[13] = -p[13];
    for (i = 0; i < 16; i++)
        m[i / 4][i % 4] = (float)p[i];
    mmode(MPROJECTION);
    /* through void *: IRIX 5's cc takes no cast to const Matrix */
    loadmatrix((void *)m);
    mmode(MVIEWING);
    for (i = 0; i < 16; i++)
        m[i / 4][i % 4] = (float)v[i];
    loadmatrix((void *)m);
    zbuffer(TRUE);
    memcpy(g->view, p, sizeof p);
    memcpy(g->view + 16, v, sizeof v);
    g->state = DRAWING;
}

void ed_og_begin(ed_ogl *g, const ed_camera *c, int style)
{
    g->cam = c;
    g->style = style;
    g->nfaces = 0;
    g->state = BEGUN;
    if (c->w != g->w || c->h != g->h) {
        viewport(0, (Screencoord)(c->w - 1), 0, (Screencoord)(c->h - 1));
        g->w = c->w;
        g->h = c->h;
    }
    /* the sky and ground: rows of the view, the top one first, each
       pixel's center on whole numbers */
    ortho2(-0.5f, (float)c->w - 0.5f, (float)c->h - 0.5f, -0.5f);
    loadmatrix((void *)ident);
    zbuffer(FALSE);
    setpattern(0);
    setlinestyle(0);
    zwritemask(0xFFFFFFFFUL);
    zclear();
}

void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb)
{
    if (g->state != BEGUN || y1 <= y0)
        return;
    cpack(abgr(rgb));
    rectf(-0.5f, (float)y0 - 0.5f, (float)g->cam->w - 0.5f,
          (float)y1 - 0.5f);
}

/* ---- faces --------------------------------------------------------- */

static void vtx(const ed_v3 *p)
{
    double d[3];

    d[0] = p->x;
    d[1] = p->y;
    d[2] = p->z;
    v3d(d);
}

/* The corners of a polygon of nl loops (from k0, indices from off0)
   in g->pt, with room in pc and tri.  Returns how many. */
static int points(ed_ogl *g, const ed_pbatch *pb, int k0, int nl,
                  int off0)
{
    int l, nidx = 0, i;

    for (l = 0; l < nl; l++)
        nidx += pb->llen[k0 + l];
    if (nidx + 2 * nl > g->cappt) {
        g->cappt = nidx + 2 * nl + nidx / 2 + 64;
        ed_free(g->pt);
        ed_free(g->pc);
        ed_free(g->tri);
        g->pt = (ed_v3 *)ed_malloc((size_t)g->cappt * sizeof *g->pt);
        g->pc = (unsigned long *)ed_malloc((size_t)g->cappt *
                                           sizeof *g->pc);
        g->tri = (int *)ed_malloc((size_t)g->cappt * 3 * sizeof *g->tri);
    }
    for (i = 0; i < nidx; i++) {
        /* (IRIX 5's cc takes no struct in ?:) */
        g->pt[i] = pb->v[pb->idx[off0 + i]];
        if (g->push != 0.0)
            g->pt[i] = ed_gv_pushed(&g->fr, g->push, g->pt[i]);
    }
    return nidx;
}

/* Draw polygon p (loops from k0, indices from off0): in the current
   color, or (smooth) with a color at each corner from the normals vn. */
static void send_poly(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    int nl = pb->nloop[p], nidx, nt, i, j, k;

    nidx = points(g, pb, k0, nl, off0);
    for (i = 0; smooth && i < nidx; i++)
        g->pc[i] = abgr(ed_gv_corner(g->cam, pb->vn + 3 * (off0 + i),
                                     back, cls, g->style, mr));
    if (smooth)
        shademodel(GOURAUD);
    if (nl == 1 && nidx <= MAXV &&
        ed_gv_convex(pb->v, pb->idx + off0, nidx, wp)) {
        bgnpolygon();
        for (i = 0; i < nidx; i++) {
            if (smooth)
                cpack(g->pc[i]);
            vtx(&g->pt[i]);
        }
        endpolygon();
    } else {
        nt = ed_g_tri(g->pt, pb->llen + k0, nl,
                      ed_v3_make(wp[0], wp[1], wp[2]), g->tri);
        for (i = 0; i < nt; i++) {
            bgnpolygon();
            for (j = 0; j < 3; j++) {
                k = g->tri[3 * i + j];
                if (smooth)
                    cpack(g->pc[k]);
                vtx(&g->pt[k]);
            }
            endpolygon();
        }
    }
    if (smooth)
        shademodel(FLAT);
}

/* ---- display lists ------------------------------------------------ */

/* > 0: the n points p go counter-clockwise about wp */
static double turn(const ed_v3 *p, int n, const double *wp)
{
    double x = 0.0, y = 0.0, z = 0.0;
    int i;

    for (i = 0; i < n; i++) {
        const ed_v3 *a = &p[i], *b = &p[(i + 1) % n];

        x += (a->y - b->y) * (a->z + b->z);
        y += (a->z - b->z) * (a->x + b->x);
        z += (a->x - b->x) * (a->y + b->y);
    }
    return x * wp[0] + y * wp[1] + z * wp[2];
}

/* corner k of polygon p: (lit, smooth) its normal, turned on the back */
static void corner(ed_ogl *g, const ed_pbatch *pb, int off0, int k,
                   int smooth, int back)
{
    float nv[3];
    int i;

    if (smooth) {
        for (i = 0; i < 3; i++)
            nv[i] = (float)(back ? -pb->vn[3 * (off0 + k) + i]
                                 : pb->vn[3 * (off0 + k) + i]);
        n3f(nv);
    }
    vtx(&g->pt[k]);
}

/* 1: L_FACES gets its faces turned over, so that backface() culls the
   sides turned away (IBM's GL has no frontface()) */
static int flipped(const ed_ogl *g)
{
#ifdef IBM_GL
    return ed_gv_ccw(g->cam);
#else
    ED_UNUSED(g);
    return 0;
#endif
}

/* the material a face's sides are lit in: plain, or faded (glowing
   ED_SW_FADE / 256 of the sky, the color c3f() gives cut to the rest) */
static void material(int faded)
{
    lmbind(MATERIAL, faded ? MAT_FADED : MAT_PLAIN);
    lmcolor(LMC_AD);
}

/* Make object L_FACES of pb in g->style: each side that may show,
   turned to that side, with its base color (Shaded, Monochrome: IRIS GL
   lights it) or its color (Hidden Line). */
static void build_faces(ed_ogl *g, const ed_pbatch *pb, unsigned long sky)
{
    static float em[] = { EMISSION, 0.0f, 0.0f, 0.0f, LMNULL };
    const unsigned long *mr;
    unsigned long rgb;
    double wp[4], pl[4];
    float f[3];
    int p, l, k = 0, off = 0, k0, off0, cls, side, smooth, i, j, nt;
    int nl, nidx, convex, rev, lit = g->style != ED_STYLE_HIDDEN, faded = 0;

    if (lit) {
        for (i = 0; i < 3; i++)
            em[i + 1] = (float)((sky >> (16 - 8 * i)) & 0xFFUL) / 255.0f *
                        (float)ED_SW_FADE / 256.0f;
        lmdef(DEFMATERIAL, MAT_FADED, 0, em);
    }
    g->flip = flipped(g);
    makeobj(g->obj[L_FACES]);
    if (lit)
        material(0);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        nl = pb->nloop[p];
        for (l = 0; l < nl; l++, k++)
            off += pb->llen[k];
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if ((cls & (ED_FC_CULLF | ED_FC_CULLB)) ==
            (ED_FC_CULLF | ED_FC_CULLB) ||
            !ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            continue;
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = lit && (cls & ED_FC_SMOOTH) && pb->vn != NULL;
        g->push = PUSH(g, pb, pl, k0, off0);
        nidx = points(g, pb, k0, nl, off0);
        convex = nl == 1 && nidx <= MAXV &&
                 ed_gv_convex(pb->v, pb->idx + off0, nidx, wp);
        nt = 0;
        rev = 0;
        if (convex)
            rev = turn(g->pt, nidx, wp) < 0.0;
        else
            nt = ed_g_tri(g->pt, pb->llen + k0, nl,
                          ed_v3_make(wp[0], wp[1], wp[2]), g->tri);
        if (lit && ((cls & ED_FC_FADED) != 0) != faded) {
            faded = !faded;
            material(faded);
        }
        for (side = 0; side < 2; side++) {
            if (cls & (side ? ED_FC_CULLB : ED_FC_CULLF))
                continue;
            if (!lit) {
                cpack(abgr(ed_sw_face_rgb(pl, side, cls, g->style, mr)));
            } else {
                rgb = ed_sw_base(side, g->style, mr);
                for (i = 0; i < 3; i++)
                    f[i] = (float)((rgb >> (16 - 8 * i)) & 0xFFUL) /
                           255.0f * (faded ? (float)(256 - ED_SW_FADE) /
                                             256.0f : 1.0f);
                c3f(f);
                if (!smooth) {
                    for (i = 0; i < 3; i++)
                        f[i] = (float)(side ? -wp[i] : wp[i]);
                    n3f(f);
                }
            }
            if (convex) {
                /* forward when the loop turns the side's way */
                bgnpolygon();
                for (i = 0; i < nidx; i++)
                    corner(g, pb, off0,
                           (rev != side) != g->flip ? nidx - 1 - i : i,
                           smooth, side);
                endpolygon();
                continue;
            }
            for (i = 0; i < nt; i++) {
                bgnpolygon();
                for (j = 0; j < 3; j++)
                    corner(g, pb, off0,
                           g->tri[3 * i + ((side != g->flip) && j > 0
                                           ? 3 - j : j)],
                           smooth, side);
                endpolygon();
            }
        }
    }
    g->push = 0.0;
    if (lit)
        material(0);
    closeobj();
}

/* the light, from the eye's upper left: bound with MVIEWING at I, it
   stays in the eye's space */
static void light(void)
{
    pushmatrix();
    loadmatrix((void *)ident);
    lmbind(LIGHT0, 1);
    popmatrix();
}

/* Draw the model's faces pb from L_FACES, as r_ogl.c's list_faces().
   Returns 0 if not drawn. */
static int list_faces(ed_ogl *g, const ed_pbatch *pb)
{
    unsigned long sky = ed_sw_rgb(ED_COL_SKY);
    int lit = g->style != ED_STYLE_HIDDEN;

    if (g->obj[L_FACES] == 0 || pb->key == 0 || g->among)
        return 0;
    if (pb->key != g->fkey || g->style != g->fstyle || sky != g->fsky ||
        flipped(g) != g->flip ||
        memcmp(g->fview, g->view, sizeof g->view) != 0) {
        g->fkey = 0;
        if ((pb->key != g->fseen ||
             memcmp(g->sview, g->view, sizeof g->view) != 0) &&
            g->uselist < 2) {
            g->fseen = pb->key;
            memcpy(g->sview, g->view, sizeof g->view);
            return 0;
        }
        build_faces(g, pb, sky);
        g->fkey = pb->key;
        g->fstyle = g->style;
        g->fsky = sky;
        memcpy(g->fview, g->view, sizeof g->view);
    }
    /* (ed_gv_ccw() is for y turned over: here the other way) */
#ifdef IBM_GL
    backface(TRUE);             /* turned over in L_FACES if need be */
#else
    if (ed_gv_ccw(g->cam))
        frontface(TRUE);
    else
        backface(TRUE);
#endif
    shademodel(GOURAUD);
    if (lit)
        light();
    callobj(g->obj[L_FACES]);
    if (lit) {
        lmbind(MATERIAL, 0);
        lmcolor(LMC_COLOR);
    }
    shademodel(FLAT);
    backface(FALSE);
#ifndef IBM_GL
    frontface(FALSE);
#endif
    return 1;
}

/* the scale figure (a later faces() of the frame): see-through, every
   other pixel, in the first batch's depth range, no depth written */
static void more_faces(ed_ogl *g, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    setpattern(PAT_CHECK);
    zwritemask(0);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            continue;
        cpack(abgr(g->style == ED_STYLE_HIDDEN || pb->rgb == NULL
                   ? 0xFFFFFFUL : pb->rgb[p]));
        send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    zwritemask(0xFFFFFFFFUL);
    setpattern(0);
}

void ed_og_faces(ed_ogl *g, const ed_pbatch *pb)
{
    const ed_camera *c;
    const unsigned long *mr;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, smooth;

    if (pb == NULL)
        return;
    if (g->state == BEGUN)
        start(g, pb);
    if (g->state != DRAWING)
        return;
    lsetdepth(g->zmin + g->zoff, g->zmax);
    if (g->nfaces++ > 0) {
        more_faces(g, pb);
        return;
    }
    if (list_faces(g, pb))
        return;
    c = g->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        back = ed_gv_back(c, pl);
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (ed_gv_culled(cls, back, g->among))
            continue;       /* the far side of a solid */
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (g->style == ED_STYLE_SHADED ||
                  g->style == ED_STYLE_MONO);
        if (!smooth)
            cpack(abgr(ed_sw_face_rgb(pl, back, cls, g->style, mr)));
        g->push = PUSH(g, pb, pl, k0, off0);
        send_poly(g, pb, p, k0, off0, wp, smooth, mr, back, cls);
    }
    g->push = 0.0;
}

/* Selected faces: dots in their color, on the faces. */
void ed_og_polys(ed_ogl *g, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (pb == NULL || pb->np <= 0)
        return;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return;
    lsetdepth(g->zmin, g->zmax - g->zoff);
    setpattern(PAT_DOTS);
    cpack(abgr(ed_sw_rgb(pb->color)));
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    setpattern(0);
}

/* ---- lines --------------------------------------------------------- */

/* the edges at .. at + n - 1 of lb */
static void send_edges(const ed_lbatch *lb, int at, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        bgnline();
        vtx(&lb->v[lb->e[2 * (at + i)]]);
        vtx(&lb->v[lb->e[2 * (at + i) + 1]]);
        endline();
    }
}

/* Draw lb from L_EDGES, as list_faces().  Returns 0 if not drawn. */
static int list_edges(ed_ogl *g, const ed_lbatch *lb)
{
    if (g->obj[L_EDGES] == 0 || lb->key == 0)
        return 0;
    if (lb->key != g->ekey) {
        g->ekey = 0;
        if (lb->key != g->eseen && g->uselist < 2) {
            g->eseen = lb->key;
            return 0;
        }
        makeobj(g->obj[L_EDGES]);
        send_edges(lb, 0, lb->ne);
        closeobj();
        g->ekey = lb->key;
    }
    callobj(g->obj[L_EDGES]);
    return 1;
}

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    int n, at, stop = 0;

    if (lb->ne <= 0)
        return 1;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return 1;
    lsetdepth(g->zmin, g->zmax - g->zoff);
    /* no depth written: of lines in one place (an edge on a line of the
       grid) the last one wins */
    zwritemask(0);
    cpack(abgr(ed_sw_rgb(lb->color)));
    setlinestyle(lb->dash == ED_DASH_SOLID ? 0
                 : lb->dash == ED_DASH_DOT ? LS_DOT : LS_DASH);
    linewidth((short)(lb->width > 1 ? lb->width : 1));
    at = list_edges(g, lb) ? lb->ne : 0;
    for (; at < lb->ne && !stop; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        send_edges(lb, at, n);
        stop = poll != NULL && poll(arg);
    }
    setlinestyle(0);
    linewidth(1);
    zwritemask(0xFFFFFFFFUL);
    return !stop;
}

/* ---- the overlays -------------------------------------------------- */

static void ov_pen(int col, int dash, int width)
{
    cpack(abgr(ed_sw_rgb(col)));
    setlinestyle(dash == ED_DASH_SOLID ? 0
                 : dash == ED_DASH_LONG ? LS_OV_LONG
                 : dash == ED_DASH_SHORT ? LS_OV_SHORT : LS_OV_DOT);
    linewidth((short)(width > 1 ? width : 1));
}

static void ov_at(int x, int y)
{
    float p[2];

    p[0] = (float)x;
    p[1] = (float)y;
    v2f(p);
}

static void ov_line(int x0, int y0, int x1, int y1)
{
    bgnline();
    ov_at(x0, y0);
    ov_at(x1, y1);
    endline();
}

/* the pixels x0 .. x1, y0 .. y1: their outline */
static void ov_frame(int x0, int y0, int x1, int y1)
{
    bgnclosedline();
    ov_at(x0, y0);
    ov_at(x1, y0);
    ov_at(x1, y1);
    ov_at(x0, y1);
    endclosedline();
}

/* n corners q (x, y each) about (cx, cy): filled in col, with an
   outline in the edges' color */
static void ov_shape(int col, int cx, int cy, const float *q, int n)
{
    float p[2];
    int pass, i;

    for (pass = 0; pass < 2; pass++) {
        ov_pen(pass ? ED_COL_EDGE : col, ED_DASH_SOLID, 1);
        if (pass)
            bgnclosedline();
        else
            bgnpolygon();
        for (i = 0; i < n; i++) {
            p[0] = (float)cx + q[2 * i];
            p[1] = (float)cy + q[2 * i + 1];
            v2f(p);
        }
        if (pass)
            endclosedline();
        else
            endpolygon();
    }
}

static void ov_glyph(const ed_oitem *o)
{
    static const float round[24] = {        /* a circle of radius 1 */
        1.0f, 0.0f, 0.866f, 0.5f, 0.5f, 0.866f, 0.0f, 1.0f, -0.5f, 0.866f,
        -0.866f, 0.5f, -1.0f, 0.0f, -0.866f, -0.5f, -0.5f, -0.866f,
        0.0f, -1.0f, 0.5f, -0.866f, 0.866f, -0.5f
    };
    float q[24], r = (float)ED_OV_RADIUS;
    int i, ri = ED_OV_RADIUS, cx = o->x0, cy = o->y0;

    switch (o->shape) {
    case ED_GL_SQUARE:
        q[0] = q[6] = q[1] = q[3] = -r;
        q[2] = q[4] = q[5] = q[7] = r;
        ov_shape(o->color, cx, cy, q, 4);
        break;
    case ED_GL_DIAMOND:
        q[0] = q[4] = q[3] = q[7] = 0.0f;
        q[1] = q[6] = -r - 1.0f;
        q[2] = q[5] = r + 1.0f;
        ov_shape(o->color, cx, cy, q, 4);
        break;
    case ED_GL_CROSS:
        ov_pen(o->color, ED_DASH_SOLID, 2);
        ov_line(cx - ri, cy - ri, cx + ri, cy + ri);
        ov_line(cx - ri, cy + ri, cx + ri, cy - ri);
        break;
    default:
        for (i = 0; i < 24; i++)
            q[i] = round[i] * r;
        ov_shape(o->color, cx, cy, q, 12);
        break;
    }
}

/* A tooltip: dark text in a pale box with a thin border, as overlay.c's,
   in IRIS GL's own font */
static void ov_text(ed_ogl *g, const ed_oitem *o)
{
    int bx, by, bw, bh, fh, down;

    if (o->text == NULL)
        return;
    fh = (int)getheight();
    down = (int)getdescender();
    /* (IRIS GL's calls take char *, not const) */
    ed_ov_tip(o, (int)strwidth((char *)o->text), fh, g->cam->w, g->cam->h,
              &bx, &by, &bw, &bh);
    cpack(abgr(ed_sw_rgb(ED_COL_TIP)));
    rectf((float)bx - 0.5f, (float)by - 0.5f, (float)(bx + bw) + 0.5f,
          (float)(by + bh) + 0.5f);
    ov_pen(ED_COL_EDGE, ED_DASH_SOLID, 1);
    ov_frame(bx, by, bx + bw, by + bh);
    cmov2((float)(bx + 3), (float)(by + 2 + fh - down));
    charstr((char *)o->text);
}

/* o[0 .. n-1] on the frame, as ed_ov_draw() draws them with X */
static void overlays(ed_ogl *g, const ed_oitem *o, int n)
{
    int i, x0, y0, x1, y1;

    /* the view's pixels, the top row first, each one's center on whole
       numbers */
    ortho2(-0.5f, (float)g->cam->w - 0.5f, (float)g->cam->h - 0.5f, -0.5f);
    loadmatrix((void *)ident);
    zbuffer(FALSE);
    setpattern(0);
    for (i = 0; i < n; i++) {
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            ov_glyph(&o[i]);
            continue;
        case ED_OV_TEXT:
            ov_text(g, &o[i]);
            continue;
        }
        ov_pen(o[i].color, o[i].dash, o[i].width);
        if (o[i].kind != ED_OV_RECT) {
            ov_line(o[i].x0, o[i].y0, o[i].x1, o[i].y1);
            continue;
        }
        x0 = o[i].x0 < o[i].x1 ? o[i].x0 : o[i].x1;
        y0 = o[i].y0 < o[i].y1 ? o[i].y0 : o[i].y1;
        x1 = o[i].x0 < o[i].x1 ? o[i].x1 : o[i].x0;
        y1 = o[i].y0 < o[i].y1 ? o[i].y1 : o[i].y0;
        ov_frame(x0, y0, x1, y1);
    }
    setlinestyle(0);
    linewidth(1);
}

/* ---- the picture --------------------------------------------------- */

void ed_og_end(ed_ogl *g, const ed_oitem *o, int n)
{
    if (g->state == IDLE)
        return;
    if (n > 0)
        overlays(g, o, n);
    g->state = IDLE;
    swapbuffers();
}

int ed_og_read(ed_ogl *g, int x, int y, int w, int h, unsigned char *rgb)
{
    ED_UNUSED(g);
    ED_UNUSED(x);
    ED_UNUSED(y);
    ED_UNUSED(w);
    ED_UNUSED(h);
    ED_UNUSED(rgb);
    return 0;
}

#else /* no IRIS GL: r_ogl.c has these calls */

extern int ed_og_none;

#endif
