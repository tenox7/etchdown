/*
 * r_gl2.c - OpenGL and IRIS GL in one program (see r_gl2.h): r_ogl.h's
 * calls, each handed to the driver that draws.
 *
 * IRIX has both libraries, AIX 3 and 4 have OpenGL and IBM's GL 3.2,
 * and a board may draw with one of them only.  On Solaris the second
 * one is Sun's XGL (r_xgl.c), for the boards OpenGL has no driver for.
 * ed_og_visual() asks
 * OpenGL first, then IRIS GL (ed_og_prefer: the other way round), and
 * ed_og_open() opens the one whose visual the window has.  With the
 * libraries loaded at run time (ED_DL) one that is not asked is not
 * loaded.
 *
 * IRIX: a process draws with one of them only.  Once OpenGL has made a
 * context, IRIS GL can't open the graphics ("ERROR #114 _GLgetfd :
 * Cannot Open Graphics"), and its library ends the process then.  So
 * after OpenGL has made one, IRIS GL is not asked: where OpenGL is
 * there and draws on the CPU, IRIS GL does that too.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"

#if defined(ED_HAVE_OGL) && \
    (defined(ED_HAVE_IGL) || defined(ED_HAVE_XGL))

#define ED_GL2_AS 1
#include "render/r_gl2.h"
#include "render/r_ogl.h"       /* OpenGL's calls: ed_o1_... */
#undef ED_R_OGL_H
#define ED_GL2_AS 0
#include "render/r_gl2.h"
#define ED_GL2_AS 2
#include "render/r_gl2.h"
#include "render/r_ogl.h"       /* IRIS GL's: ed_o2_... */
#undef ED_R_OGL_H
#define ED_GL2_AS 0
#include "render/r_gl2.h"
#include "render/r_ogl.h"       /* the program's: ed_og_... */

struct ed_ogl {                 /* one of the two */
    ed_o1gl *o1;
    ed_o2gl *o2;
};

#if defined(__sgi) || defined(sgi)
#define ONE_A_PROCESS 1
#else
#define ONE_A_PROCESS 0
#endif

static int      first = 1;      /* the driver asked first: 1 or 2 */
static VisualID vis[3];         /* the visual each one gave last */
static int      gl_made;        /* OpenGL has made a context here */

void ed_og_prefer(int iris)
{
    first = iris ? 2 : 1;
}

VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    VisualID id;
    int k, d;

    vis[1] = vis[2] = 0;
    for (k = 0; k < 2; k++) {
        d = k == 0 ? first : 3 - first;
        if (d == 2 && ONE_A_PROCESS && gl_made)
            continue;
        id = d == 1 ? ed_o1_visual(dpy, scr, hard)
                    : ed_o2_visual(dpy, scr, hard);
        /* (OpenGL makes a context to see what draws, where it has a
           visual at all) */
        if (d == 1 && hard && (id != 0 || ed_o1_visual(dpy, scr, 0) != 0))
            gl_made = 1;
        if (id != 0) {
            vis[d] = id;
            return id;
        }
    }
    return 0;
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *v, XFontStruct *font,
                   char *why, size_t n)
{
    VisualID id = XVisualIDFromVisual(v);
    char why2[200];
    ed_ogl *g;
    int k, d;

    g = (ed_ogl *)ed_malloc(sizeof *g);
    g->o1 = NULL;
    g->o2 = NULL;
    why2[0] = '\0';
    if (n > 0)
        why[0] = '\0';
    for (k = 0; k < 2; k++) {
        d = k == 0 ? first : 3 - first;
        /* a visual that one of them gave is that one's alone */
        if (vis[3 - d] == id && vis[d] != id)
            continue;
        if (d == 2 && ONE_A_PROCESS && gl_made)
            continue;
        /* (the first one's reason is the one told) */
        if (d == 1) {
            gl_made = 1;
            g->o1 = ed_o1_open(dpy, win, v, font, k == 0 ? why : why2,
                               k == 0 ? n : sizeof why2);
        } else {
            g->o2 = ed_o2_open(dpy, win, v, font, k == 0 ? why : why2,
                               k == 0 ? n : sizeof why2);
        }
        if (g->o1 != NULL || g->o2 != NULL)
            return g;
    }
    if (n > 0 && why[0] == '\0')
        ed_strlcpy(why, why2[0] != '\0' ? why2 : "no OpenGL, no IRIS GL",
                   n);
    ed_free(g);
    return NULL;
}

int ed_og_load(char *why, size_t n)
{
    if (first == 1)
        return ed_o1_load(why, n) || ed_o2_load(NULL, 0);
    return ed_o2_load(why, n) || ed_o1_load(NULL, 0);
}

int ed_og_there(void)
{
    return ed_o1_there() || ed_o2_there();
}

const char *ed_og_name(const ed_ogl *g)
{
    return g->o1 != NULL ? ed_o1_name(g->o1) : ed_o2_name(g->o2);
}

void ed_og_info(ed_ogl *g, ed_sbuf *b)
{
    if (g->o1 != NULL)
        ed_o1_info(g->o1, b);
    else
        ed_o2_info(g->o2, b);
}

int ed_og_soft(const ed_ogl *g)
{
    return g->o1 != NULL ? ed_o1_soft(g->o1) : ed_o2_soft(g->o2);
}

void ed_og_colors(ed_ogl *g, ed_paint_fn fn, void *ctx)
{
    if (g->o1 != NULL)
        ed_o1_colors(g->o1, fn, ctx);
    else
        ed_o2_colors(g->o2, fn, ctx);
}

int ed_og_paints(const ed_ogl *g)
{
    return g->o1 != NULL ? ed_o1_paints(g->o1) : ed_o2_paints(g->o2);
}

int ed_og_quick(ed_ogl *g, const ed_camera *c, const ed_pbatch *pb)
{
    return g->o1 != NULL ? ed_o1_quick(g->o1, c, pb)
                         : ed_o2_quick(g->o2, c, pb);
}

void ed_og_begin(ed_ogl *g, const ed_camera *c, int style)
{
    if (g->o1 != NULL)
        ed_o1_begin(g->o1, c, style);
    else
        ed_o2_begin(g->o2, c, style);
}

void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb)
{
    if (g->o1 != NULL)
        ed_o1_band(g->o1, y0, y1, rgb);
    else
        ed_o2_band(g->o2, y0, y1, rgb);
}

void ed_og_faces(ed_ogl *g, const ed_pbatch *pb)
{
    if (g->o1 != NULL)
        ed_o1_faces(g->o1, pb);
    else
        ed_o2_faces(g->o2, pb);
}

void ed_og_polys(ed_ogl *g, const ed_pbatch *pb)
{
    if (g->o1 != NULL)
        ed_o1_polys(g->o1, pb);
    else
        ed_o2_polys(g->o2, pb);
}

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    return g->o1 != NULL ? ed_o1_lines(g->o1, lb, poll, arg)
                         : ed_o2_lines(g->o2, lb, poll, arg);
}

void ed_og_end(ed_ogl *g, const ed_oitem *o, int n)
{
    if (g->o1 != NULL)
        ed_o1_end(g->o1, o, n);
    else
        ed_o2_end(g->o2, o, n);
}

int ed_og_read(ed_ogl *g, int x, int y, int w, int h, unsigned char *rgb)
{
    return g->o1 != NULL ? ed_o1_read(g->o1, x, y, w, h, rgb)
                         : ed_o2_read(g->o2, x, y, w, h, rgb);
}

void ed_og_close(ed_ogl *g)
{
    if (g == NULL)
        return;
    if (g->o1 != NULL)
        ed_o1_close(g->o1);
    if (g->o2 != NULL)
        ed_o2_close(g->o2);
    ed_free(g);
}

#else /* one of them, or none: r_ogl.c or r_igl.c has these calls */

extern int ed_og_none;

#endif
