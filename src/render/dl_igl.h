/*
 * dl_igl.h - IRIS GL loaded at run time (cc -DED_DL): the functions
 * r_igl.c calls, as pointers in one table, so that the program starts
 * on a machine without the library.  Two lists: SGI's IRIS GL, and
 * IBM's GL 3.2 on AIX (IBM_GL), with the types of each one's gl.h.
 *
 * For r_igl.c alone, after <gl/gl.h> and <gl/glws.h>.  As dl_ogl.h:
 * the file includes itself for its list, each function is declared
 * again from its line (a header that says something else is a compile
 * error) and its name becomes the table's pointer.  A new call in
 * r_igl.c needs a line in each list and a #define.
 */
#ifndef F

#include <stddef.h>

struct dl_igl {
#define F(r, n, a) r (*n) a;
#include "render/dl_igl.h"
#undef F
};

#define F(r, n, a) extern r n a;
#include "render/dl_igl.h"
#undef F

static struct dl_igl dl_ig;

static const char *const dl_ig_names[] = {
#define F(r, n, a) #n,
#include "render/dl_igl.h"
#undef F
    NULL
};

static const size_t dl_ig_offs[] = {
#define F(r, n, a) offsetof(struct dl_igl, n),
#include "render/dl_igl.h"
#undef F
    0
};

/* the library (see ed_dl_bind) */
static const char *const dl_ig_libs[] = {
#ifdef IBM_GL
    "libgl.a(shr.o)",
#else
    "libgl.so",
#endif
    NULL
};

#ifdef IBM_GL
#define winX          (*dl_ig.winX)
#else
#define GLXgetconfig  (*dl_ig.GLXgetconfig)
#define GLXlink       (*dl_ig.GLXlink)
#define GLXunlink     (*dl_ig.GLXunlink)
#define GLXwinset     (*dl_ig.GLXwinset)
#define frontface     (*dl_ig.frontface)
#endif
#define RGBmode       (*dl_ig.RGBmode)
#define backbuffer    (*dl_ig.backbuffer)
#define backface      (*dl_ig.backface)
#define bgnclosedline (*dl_ig.bgnclosedline)
#define bgnline       (*dl_ig.bgnline)
#define bgnpolygon    (*dl_ig.bgnpolygon)
#define c3f           (*dl_ig.c3f)
#define callobj       (*dl_ig.callobj)
#define charstr       (*dl_ig.charstr)
#define closeobj      (*dl_ig.closeobj)
#define cmov2         (*dl_ig.cmov2)
#define cpack         (*dl_ig.cpack)
#define deflinestyle  (*dl_ig.deflinestyle)
#define defpattern    (*dl_ig.defpattern)
#define delobj        (*dl_ig.delobj)
#define doublebuffer  (*dl_ig.doublebuffer)
#define endclosedline (*dl_ig.endclosedline)
#define endline       (*dl_ig.endline)
#define endpolygon    (*dl_ig.endpolygon)
#define frontbuffer   (*dl_ig.frontbuffer)
#define gconfig       (*dl_ig.gconfig)
#define genobj        (*dl_ig.genobj)
#define getdescender  (*dl_ig.getdescender)
#define getgdesc      (*dl_ig.getgdesc)
#define getheight     (*dl_ig.getheight)
#define gversion      (*dl_ig.gversion)
#define linewidth     (*dl_ig.linewidth)
#define lmbind        (*dl_ig.lmbind)
#define lmcolor       (*dl_ig.lmcolor)
#define lmdef         (*dl_ig.lmdef)
#define loadmatrix    (*dl_ig.loadmatrix)
#define lsetdepth     (*dl_ig.lsetdepth)
#define lsrepeat      (*dl_ig.lsrepeat)
#define makeobj       (*dl_ig.makeobj)
#define mmode         (*dl_ig.mmode)
#define n3f           (*dl_ig.n3f)
#define ortho2        (*dl_ig.ortho2)
#define popmatrix     (*dl_ig.popmatrix)
#define pushmatrix    (*dl_ig.pushmatrix)
#define rectf         (*dl_ig.rectf)
#define setlinestyle  (*dl_ig.setlinestyle)
#define setpattern    (*dl_ig.setpattern)
#define shademodel    (*dl_ig.shademodel)
#define strwidth      (*dl_ig.strwidth)
#define subpixel      (*dl_ig.subpixel)
#define swapbuffers   (*dl_ig.swapbuffers)
#define v2f           (*dl_ig.v2f)
#define v3d           (*dl_ig.v3d)
#define viewport      (*dl_ig.viewport)
#define winset        (*dl_ig.winset)
#define zbuffer       (*dl_ig.zbuffer)
#define zclear        (*dl_ig.zclear)
#define zfunction     (*dl_ig.zfunction)
#define zwritemask    (*dl_ig.zwritemask)

#elif defined(IBM_GL) /* F: IBM's list */

F(void, RGBmode, (void))
F(void, backbuffer, (long))
F(void, backface, (long))
F(void, bgnclosedline, (void))
F(void, bgnline, (void))
F(void, bgnpolygon, (void))
F(void, c3f, (Float32[3]))
F(void, callobj, (long))
F(void, charstr, (char *))
F(void, closeobj, (void))
F(void, cmov2, (Coord, Coord))
F(void, cpack, (Uint32))
F(void, deflinestyle, (Int16, Linestyle))
F(void, defpattern, (Int16, Int16, Int16 *))
F(void, delobj, (long))
F(void, doublebuffer, (void))
F(void, endclosedline, (void))
F(void, endline, (void))
F(void, endpolygon, (void))
F(void, frontbuffer, (long))
F(void, gconfig, (void))
F(long, genobj, (void))
F(Int32, getdescender, (void))
F(Int32, getgdesc, (Int32))
F(Int32, getheight, (void))
F(Int32, gversion, (Char8[12]))
F(void, linewidth, (Int16))
F(void, lmbind, (Int32, Int32))
F(void, lmcolor, (Int32))
F(void, lmdef, (Int16, Int16, Int16, Float32[]))
F(void, loadmatrix, (Matrix))
F(void, lsetdepth, (Int32, Int32))
F(void, lsrepeat, (Int32))
F(void, makeobj, (long))
F(void, mmode, (Int16))
F(void, n3f, (Float32[3]))
F(void, ortho2, (Coord, Coord, Coord, Coord))
F(void, popmatrix, (void))
F(void, pushmatrix, (void))
F(void, rectf, (Coord, Coord, Coord, Coord))
F(void, setlinestyle, (Int32))
F(void, setpattern, (Int16))
F(void, shademodel, (Int32))
F(Int32, strwidth, (char *))
F(void, subpixel, (long))
F(void, swapbuffers, (void))
F(void, v2f, (Float32[2]))
F(void, v3d, (Float64[3]))
F(void, viewport, (Screencoord, Screencoord, Screencoord, Screencoord))
F(short, winX, (Display *, Window))
F(void, winset, (Int32))
F(void, zbuffer, (long))
F(void, zclear, (void))
F(void, zfunction, (Int32))
F(void, zwritemask, (Int32))

#else /* F: SGI's list */

F(GLXconfig *, GLXgetconfig, (void *, long, GLXconfig *))
F(long, GLXlink, (void *, GLXconfig *))
F(long, GLXunlink, (void *, unsigned long))
F(long, GLXwinset, (void *, unsigned long))
F(void, RGBmode, (void))
F(void, backbuffer, (Boolean))
F(void, backface, (Boolean))
F(void, bgnclosedline, (void))
F(void, bgnline, (void))
F(void, bgnpolygon, (void))
F(void, c3f, (const float[3]))
F(void, callobj, (Object))
F(void, charstr, (String))
F(void, closeobj, (void))
F(void, cmov2, (Coord, Coord))
F(void, cpack, (unsigned long))
F(void, deflinestyle, (short, Linestyle))
F(void, defpattern, (short, short, const unsigned short[]))
F(void, delobj, (Object))
F(void, doublebuffer, (void))
F(void, endclosedline, (void))
F(void, endline, (void))
F(void, endpolygon, (void))
F(void, frontbuffer, (Boolean))
F(void, frontface, (Boolean))
F(void, gconfig, (void))
F(Object, genobj, (void))
F(long, getdescender, (void))
F(long, getgdesc, (long))
F(long, getheight, (void))
F(long, gversion, (char[12]))
F(void, linewidth, (short))
F(void, lmbind, (short, short))
F(void, lmcolor, (long))
F(void, lmdef, (short, short, short, const float[]))
F(void, loadmatrix, (const Matrix))
F(void, lsetdepth, (long, long))
F(void, lsrepeat, (long))
F(void, makeobj, (Object))
F(void, mmode, (short))
F(void, n3f, (const float[3]))
F(void, ortho2, (Coord, Coord, Coord, Coord))
F(void, popmatrix, (void))
F(void, pushmatrix, (void))
F(void, rectf, (Coord, Coord, Coord, Coord))
F(void, setlinestyle, (short))
F(void, setpattern, (short))
F(void, shademodel, (long))
F(long, strwidth, (String))
F(void, subpixel, (Boolean))
F(void, swapbuffers, (void))
F(void, v2f, (const float[2]))
F(void, v3d, (const double[3]))
F(void, viewport, (Screencoord, Screencoord, Screencoord, Screencoord))
F(void, winset, (long))
F(void, zbuffer, (Boolean))
F(void, zclear, (void))
F(void, zfunction, (long))
F(void, zwritemask, (unsigned long))

#endif /* F */
