/*
 * dl_ogl.h - OpenGL, GLU and GLX loaded at run time (cc -DED_DL): the
 * functions r_ogl.c calls, as pointers in one table, so that the
 * program starts on a machine without the libraries.
 *
 * For r_ogl.c alone, after the system's GL headers and its own
 * HAVE_OFFSET and OLD_GLU.  The file includes itself for its list: one
 * F(type, name, parameters) line for each function.  Each function is
 * declared again from that line, so a system header that says something
 * else is a compile error; then its name becomes the table's pointer.
 * A new call in r_ogl.c needs a line in the list and a #define.
 */
#ifndef F

#include <stddef.h>

struct dl_ogl {
#define F(r, n, a) r (*n) a;
#include "render/dl_ogl.h"
#undef F
};

#define F(r, n, a) extern r n a;
#include "render/dl_ogl.h"
#undef F

static struct dl_ogl dl_og;

static const char *const dl_og_names[] = {
#define F(r, n, a) #n,
#include "render/dl_ogl.h"
#undef F
    NULL
};

static const size_t dl_og_offs[] = {
#define F(r, n, a) offsetof(struct dl_ogl, n),
#include "render/dl_ogl.h"
#undef F
    0
};

/* the libraries: GL, then GLU (see ed_dl_bind) */
static const char *const dl_og_libs[] = {
#if defined(__hpux) && defined(__ia64)
    "/opt/graphics/OpenGL/lib/hpux32/libGL.so.2|"
    "/opt/graphics/OpenGL/lib/hpux32/libGL.so|"
    "/opt/graphics/OpenGL/lib/hpux64/libGL.so.2|"
    "/opt/graphics/OpenGL/lib/hpux64/libGL.so",
    "/opt/graphics/OpenGL/lib/hpux32/libGLU.so.2|"
    "/opt/graphics/OpenGL/lib/hpux32/libGLU.so|"
    "/opt/graphics/OpenGL/lib/hpux64/libGLU.so.2|"
    "/opt/graphics/OpenGL/lib/hpux64/libGLU.so",
#elif defined(__hpux) && defined(__LP64__)
    "/opt/graphics/OpenGL/lib/pa20_64/libGL.2|"
    "/opt/graphics/OpenGL/lib/pa20_64/libGL.sl",
    "/opt/graphics/OpenGL/lib/pa20_64/libGLU.2|"
    "/opt/graphics/OpenGL/lib/pa20_64/libGLU.sl",
#elif defined(__hpux)
    "/opt/graphics/OpenGL/lib/libGL.2|/opt/graphics/OpenGL/lib/libGL.sl|"
    "/opt/graphics/OpenGL/lib/libGL.1",
    "/opt/graphics/OpenGL/lib/libGLU.2|/opt/graphics/OpenGL/lib/libGLU.sl|"
    "/opt/graphics/OpenGL/lib/libGLU.1",
#elif defined(_AIX)
    "libGL.a(shr.o)",
    "libGLU.a(shr.o)",
#elif defined(__sgi) || defined(sgi)
    "libGL.so",
    "libGLU.so",
#else
    "libGL.so.1|/usr/openwin/lib/libGL.so.1|libGL.so",
    "libGLU.so.1|/usr/openwin/lib/libGLU.so.1|libGLU.so",
#endif
    NULL
};

#define glBegin                  (*dl_og.glBegin)
#define glBitmap                 (*dl_og.glBitmap)
#define glCallList               (*dl_og.glCallList)
#define glCallLists              (*dl_og.glCallLists)
#define glClear                  (*dl_og.glClear)
#define glColor3fv               (*dl_og.glColor3fv)
#define glColor3ub               (*dl_og.glColor3ub)
#define glColorMaterial          (*dl_og.glColorMaterial)
#define glCullFace               (*dl_og.glCullFace)
#define glDeleteLists            (*dl_og.glDeleteLists)
#define glDepthFunc              (*dl_og.glDepthFunc)
#define glDepthMask              (*dl_og.glDepthMask)
#define glDepthRange             (*dl_og.glDepthRange)
#define glDisable                (*dl_og.glDisable)
#define glDrawBuffer             (*dl_og.glDrawBuffer)
#define glEnable                 (*dl_og.glEnable)
#define glEnd                    (*dl_og.glEnd)
#define glEndList                (*dl_og.glEndList)
#define glFinish                 (*dl_og.glFinish)
#define glFrontFace              (*dl_og.glFrontFace)
#define glGenLists               (*dl_og.glGenLists)
#define glGetBooleanv            (*dl_og.glGetBooleanv)
#define glGetError               (*dl_og.glGetError)
#define glGetFloatv              (*dl_og.glGetFloatv)
#define glGetIntegerv            (*dl_og.glGetIntegerv)
#define glGetString              (*dl_og.glGetString)
#define glLightModelfv           (*dl_og.glLightModelfv)
#define glLightfv                (*dl_og.glLightfv)
#define glLineStipple            (*dl_og.glLineStipple)
#define glLineWidth              (*dl_og.glLineWidth)
#define glListBase               (*dl_og.glListBase)
#define glLoadIdentity           (*dl_og.glLoadIdentity)
#define glLoadMatrixd            (*dl_og.glLoadMatrixd)
#define glMaterialfv             (*dl_og.glMaterialfv)
#define glMatrixMode             (*dl_og.glMatrixMode)
#define glNewList                (*dl_og.glNewList)
#define glNormal3f               (*dl_og.glNormal3f)
#define glOrtho                  (*dl_og.glOrtho)
#define glPixelStorei            (*dl_og.glPixelStorei)
#define glPolygonOffset          (*dl_og.glPolygonOffset)
#define glPolygonStipple         (*dl_og.glPolygonStipple)
#define glRasterPos2i            (*dl_og.glRasterPos2i)
#define glReadBuffer             (*dl_og.glReadBuffer)
#define glReadPixels             (*dl_og.glReadPixels)
#define glRecti                  (*dl_og.glRecti)
#define glShadeModel             (*dl_og.glShadeModel)
#define glVertex2f               (*dl_og.glVertex2f)
#define glVertex3d               (*dl_og.glVertex3d)
#define glVertex3dv              (*dl_og.glVertex3dv)
#define glViewport               (*dl_og.glViewport)
#define gluNewTess               (*dl_og.gluNewTess)
#define gluDeleteTess            (*dl_og.gluDeleteTess)
#define gluTessCallback          (*dl_og.gluTessCallback)
#define gluTessVertex            (*dl_og.gluTessVertex)
#define gluBeginPolygon          (*dl_og.gluBeginPolygon)
#define gluNextContour           (*dl_og.gluNextContour)
#define gluEndPolygon            (*dl_og.gluEndPolygon)
#define gluTessNormal            (*dl_og.gluTessNormal)
#define gluTessProperty          (*dl_og.gluTessProperty)
#define gluTessBeginPolygon      (*dl_og.gluTessBeginPolygon)
#define gluTessBeginContour      (*dl_og.gluTessBeginContour)
#define gluTessEndContour        (*dl_og.gluTessEndContour)
#define gluTessEndPolygon        (*dl_og.gluTessEndPolygon)
#define gluGetString             (*dl_og.gluGetString)
#define glXQueryExtension        (*dl_og.glXQueryExtension)
#define glXQueryVersion          (*dl_og.glXQueryVersion)
#define glXGetConfig             (*dl_og.glXGetConfig)
#define glXCreateContext         (*dl_og.glXCreateContext)
#define glXDestroyContext        (*dl_og.glXDestroyContext)
#define glXMakeCurrent           (*dl_og.glXMakeCurrent)
#define glXIsDirect              (*dl_og.glXIsDirect)
#define glXSwapBuffers           (*dl_og.glXSwapBuffers)
#define glXUseXFont              (*dl_og.glXUseXFont)
#define glXGetClientString       (*dl_og.glXGetClientString)
#define glXQueryServerString     (*dl_og.glXQueryServerString)
#define glXQueryExtensionsString (*dl_og.glXQueryExtensionsString)

#else /* F: the list */

F(void, glBegin, (GLenum))
F(void, glBitmap, (GLsizei, GLsizei, GLfloat, GLfloat, GLfloat, GLfloat,
                   const GLubyte *))
F(void, glCallList, (GLuint))
F(void, glCallLists, (GLsizei, GLenum, const GLvoid *))
F(void, glClear, (GLbitfield))
F(void, glColor3fv, (const GLfloat *))
F(void, glColor3ub, (GLubyte, GLubyte, GLubyte))
F(void, glColorMaterial, (GLenum, GLenum))
F(void, glCullFace, (GLenum))
F(void, glDeleteLists, (GLuint, GLsizei))
F(void, glDepthFunc, (GLenum))
F(void, glDepthMask, (GLboolean))
F(void, glDepthRange, (GLclampd, GLclampd))
F(void, glDisable, (GLenum))
F(void, glDrawBuffer, (GLenum))
F(void, glEnable, (GLenum))
F(void, glEnd, (void))
F(void, glEndList, (void))
F(void, glFinish, (void))
F(void, glFrontFace, (GLenum))
F(GLuint, glGenLists, (GLsizei))
F(void, glGetBooleanv, (GLenum, GLboolean *))
F(GLenum, glGetError, (void))
F(void, glGetFloatv, (GLenum, GLfloat *))
F(void, glGetIntegerv, (GLenum, GLint *))
F(const GLubyte *, glGetString, (GLenum))
F(void, glLightModelfv, (GLenum, const GLfloat *))
F(void, glLightfv, (GLenum, GLenum, const GLfloat *))
F(void, glLineStipple, (GLint, GLushort))
F(void, glLineWidth, (GLfloat))
F(void, glListBase, (GLuint))
F(void, glLoadIdentity, (void))
F(void, glLoadMatrixd, (const GLdouble *))
F(void, glMaterialfv, (GLenum, GLenum, const GLfloat *))
F(void, glMatrixMode, (GLenum))
F(void, glNewList, (GLuint, GLenum))
F(void, glNormal3f, (GLfloat, GLfloat, GLfloat))
F(void, glOrtho, (GLdouble, GLdouble, GLdouble, GLdouble, GLdouble,
                  GLdouble))
F(void, glPixelStorei, (GLenum, GLint))
#ifdef HAVE_OFFSET
F(void, glPolygonOffset, (GLfloat, GLfloat))
#endif
F(void, glPolygonStipple, (const GLubyte *))
F(void, glRasterPos2i, (GLint, GLint))
F(void, glReadBuffer, (GLenum))
F(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum,
                       GLvoid *))
F(void, glRecti, (GLint, GLint, GLint, GLint))
F(void, glShadeModel, (GLenum))
F(void, glVertex2f, (GLfloat, GLfloat))
F(void, glVertex3d, (GLdouble, GLdouble, GLdouble))
F(void, glVertex3dv, (const GLdouble *))
F(void, glViewport, (GLint, GLint, GLsizei, GLsizei))

F(GLUtesselator *, gluNewTess, (void))
F(void, gluDeleteTess, (GLUtesselator *))
F(void, gluTessCallback, (GLUtesselator *, GLenum, DL_TESS_FN))
F(void, gluTessVertex, (GLUtesselator *, GLdouble *, GLvoid *))
#ifdef OLD_GLU
F(void, gluBeginPolygon, (GLUtesselator *))
F(void, gluNextContour, (GLUtesselator *, GLenum))
F(void, gluEndPolygon, (GLUtesselator *))
#else
F(void, gluTessNormal, (GLUtesselator *, GLdouble, GLdouble, GLdouble))
F(void, gluTessProperty, (GLUtesselator *, GLenum, GLdouble))
F(void, gluTessBeginPolygon, (GLUtesselator *, GLvoid *))
F(void, gluTessBeginContour, (GLUtesselator *))
F(void, gluTessEndContour, (GLUtesselator *))
F(void, gluTessEndPolygon, (GLUtesselator *))
#endif
#ifdef GLU_VERSION
F(const GLubyte *, gluGetString, (GLenum))
#endif

F(Bool, glXQueryExtension, (Display *, int *, int *))
F(Bool, glXQueryVersion, (Display *, int *, int *))
F(int, glXGetConfig, (Display *, XVisualInfo *, int, int *))
F(GLXContext, glXCreateContext, (Display *, XVisualInfo *, GLXContext,
                                 Bool))
F(void, glXDestroyContext, (Display *, GLXContext))
F(Bool, glXMakeCurrent, (Display *, GLXDrawable, GLXContext))
F(Bool, glXIsDirect, (Display *, GLXContext))
F(void, glXSwapBuffers, (Display *, GLXDrawable))
F(void, glXUseXFont, (Font, int, int, int))
#ifdef GLX_VERSION_1_1
F(const char *, glXGetClientString, (Display *, int))
F(const char *, glXQueryServerString, (Display *, int, int))
F(const char *, glXQueryExtensionsString, (Display *, int))
#endif

#endif /* F */
