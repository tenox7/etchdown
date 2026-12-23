/*
 * dl_pex.h - PEXlib loaded at run time (cc -DED_DL): the functions
 * r_pex.c calls, as pointers in one table, so that the program starts
 * on a machine without the library.
 *
 * For r_pex.c alone, after <X11/PEX5/PEXlib.h>.  As dl_ogl.h: the file
 * includes itself for its list, each function is declared again from
 * its line (a header that says something else is a compile error) and
 * its name becomes the table's pointer.  A V(type, name) line is a
 * variable of the library: HP's PEXOCRender is one.  A new call in
 * r_pex.c needs a line in the list and a #define.
 */
#ifndef F

#include <stddef.h>

struct dl_pex {
#define F(r, n, a) r (*n) a;
#define V(t, n) t *n;
#include "render/dl_pex.h"
#undef F
#undef V
};

#define F(r, n, a) extern r n a;
#define V(t, n) extern t n;
#include "render/dl_pex.h"
#undef F
#undef V

static struct dl_pex dl_px;

static const char *const dl_px_names[] = {
#define F(r, n, a) #n,
#define V(t, n) "=" #n,
#include "render/dl_pex.h"
#undef F
#undef V
    NULL
};

static const size_t dl_px_offs[] = {
#define F(r, n, a) offsetof(struct dl_pex, n),
#define V(t, n) offsetof(struct dl_pex, n),
#include "render/dl_pex.h"
#undef F
#undef V
    0
};

/* the library (see ed_dl_bind): HP-UX 9 has it in /usr/lib, 10.20 and
   11.x in /opt/graphics/PEX5/lib */
static const char *const dl_px_libs[] = {
#if defined(__hpux)
    "/opt/graphics/PEX5/lib/libPEX5.3|/opt/graphics/PEX5/lib/libPEX5.2|"
    "/opt/graphics/PEX5/lib/libPEX5.1|/opt/graphics/PEX5/lib/libPEX5.sl|"
    "/usr/lib/libPEX5.sl",
#else
    "libPEX5.so.6|libPEX5.so",
#endif
    NULL
};

#define PEXBeginRendering          (*dl_px.PEXBeginRendering)
#define PEXChangeRenderer          (*dl_px.PEXChangeRenderer)
#define PEXCreateLookupTable       (*dl_px.PEXCreateLookupTable)
#define PEXCreateRenderer          (*dl_px.PEXCreateRenderer)
#define PEXEndRendering            (*dl_px.PEXEndRendering)
#define PEXFillArea                (*dl_px.PEXFillArea)
#define PEXFillAreaSetWithData     (*dl_px.PEXFillAreaSetWithData)
#define PEXFreeEnumInfo            (*dl_px.PEXFreeEnumInfo)
#define PEXFreeLookupTable         (*dl_px.PEXFreeLookupTable)
#define PEXFreeRenderer            (*dl_px.PEXFreeRenderer)
#define PEXGetEnumTypeInfo         (*dl_px.PEXGetEnumTypeInfo)
#define PEXGetImpDepConstants      (*dl_px.PEXGetImpDepConstants)
#define PEXInitialize              (*dl_px.PEXInitialize)
#define PEXMatchRenderingTargets   (*dl_px.PEXMatchRenderingTargets)
#define PEXPolylineSetWithData     (*dl_px.PEXPolylineSetWithData)
#define PEXSetInteriorStyle        (*dl_px.PEXSetInteriorStyle)
#define PEXSetInteriorStyleIndex   (*dl_px.PEXSetInteriorStyleIndex)
#define PEXSetLineColor            (*dl_px.PEXSetLineColor)
#define PEXSetLineType             (*dl_px.PEXSetLineType)
#define PEXSetLineWidth            (*dl_px.PEXSetLineWidth)
#define PEXSetReflectionAttributes (*dl_px.PEXSetReflectionAttributes)
#define PEXSetReflectionModel      (*dl_px.PEXSetReflectionModel)
#define PEXSetSurfaceColor         (*dl_px.PEXSetSurfaceColor)
#define PEXSetSurfaceInterpMethod  (*dl_px.PEXSetSurfaceInterpMethod)
#define PEXSetTableEntries         (*dl_px.PEXSetTableEntries)
#define PEXSetViewIndex            (*dl_px.PEXSetViewIndex)

#ifdef __hpux
#define PEXOCRender                (*dl_px.PEXOCRender)
#endif

#else /* F: the list */

#ifdef __hpux
V(PEXOCRequestType, PEXOCRender)
#endif
F(void, PEXBeginRendering, (Display *, Drawable, PEXRenderer))
F(void, PEXChangeRenderer, (Display *, PEXRenderer, unsigned long,
                            PEXRendererAttributes *))
F(PEXLookupTable, PEXCreateLookupTable, (Display *, Drawable, int))
F(PEXRenderer, PEXCreateRenderer, (Display *, Drawable, unsigned long,
                                   PEXRendererAttributes *))
F(void, PEXEndRendering, (Display *, PEXRenderer, int))
F(void, PEXFillArea, (Display *, XID, PEXOCRequestType, int, int,
                      unsigned int, PEXCoord *))
F(void, PEXFillAreaSetWithData, (Display *, XID, PEXOCRequestType, int, int,
                                 int, unsigned int, unsigned int, int,
                                 unsigned int, PEXFacetData *,
                                 PEXListOfVertex *))
F(void, PEXFreeEnumInfo, (unsigned long, unsigned long *, PEXEnumTypeDesc *))
F(void, PEXFreeLookupTable, (Display *, PEXLookupTable))
F(void, PEXFreeRenderer, (Display *, PEXRenderer))
F(Status, PEXGetEnumTypeInfo, (Display *, Drawable, unsigned long, int *,
                               unsigned long, unsigned long **,
                               PEXEnumTypeDesc **))
F(Status, PEXGetImpDepConstants, (Display *, Drawable, unsigned long,
                                  unsigned short *, PEXImpDepConstant **))
F(int, PEXInitialize, (Display *, PEXExtensionInfo **, int, char *))
F(Status, PEXMatchRenderingTargets, (Display *, Drawable, int, int, Visual *,
                                     unsigned long, unsigned long *,
                                     PEXRenderingTarget **))
F(void, PEXPolylineSetWithData, (Display *, XID, PEXOCRequestType,
                                 unsigned int, int, unsigned int,
                                 PEXListOfVertex *))
F(void, PEXSetInteriorStyle, (Display *, XID, PEXOCRequestType, int))
F(void, PEXSetInteriorStyleIndex, (Display *, XID, PEXOCRequestType, int))
F(void, PEXSetLineColor, (Display *, XID, PEXOCRequestType, int, PEXColor *))
F(void, PEXSetLineType, (Display *, XID, PEXOCRequestType, int))
F(void, PEXSetLineWidth, (Display *, XID, PEXOCRequestType, double))
F(void, PEXSetReflectionAttributes, (Display *, XID, PEXOCRequestType,
                                     PEXReflectionAttributes *))
F(void, PEXSetReflectionModel, (Display *, XID, PEXOCRequestType, int))
F(void, PEXSetSurfaceColor, (Display *, XID, PEXOCRequestType, int,
                             PEXColor *))
F(void, PEXSetSurfaceInterpMethod, (Display *, XID, PEXOCRequestType, int))
F(void, PEXSetTableEntries, (Display *, PEXLookupTable, unsigned int,
                             unsigned int, int, PEXPointer))
F(void, PEXSetViewIndex, (Display *, XID, PEXOCRequestType, unsigned int))

#endif /* F */
