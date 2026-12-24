/*
 * dl_xgl.h - Sun's XGL loaded at run time (cc -DED_DL): the functions
 * r_xgl.c calls, as pointers in one table, so that the program starts
 * on a machine without the library (it is not in /usr/lib, and Solaris
 * 8 has none).
 *
 * For r_xgl.c alone, after <xgl/xgl.h>.  As dl_ogl.h: the file
 * includes itself for its list, each function is declared again from
 * its line (a header that says something else is a compile error) and
 * its name becomes the table's pointer.  A new call in r_xgl.c needs a
 * line in the list and a #define.
 */
#ifndef F

#include <stddef.h>

struct dl_xgl {
#define F(r, n, a) r (*n) a;
#include "render/dl_xgl.h"
#undef F
};

#define F(r, n, a) extern r n a;
#include "render/dl_xgl.h"
#undef F

static struct dl_xgl dl_xg;

static const char *const dl_xg_names[] = {
#define F(r, n, a) #n,
#include "render/dl_xgl.h"
#undef F
    NULL
};

static const size_t dl_xg_offs[] = {
#define F(r, n, a) offsetof(struct dl_xgl, n),
#include "render/dl_xgl.h"
#undef F
    0
};

/* the library (see ed_dl_bind): where SUNWxglrt puts it */
static const char *const dl_xg_libs[] = {
    "libxgl.so.3|/opt/SUNWits/Graphics-sw/xgl/lib/libxgl.so.3|"
    "/opt/SUNWits/Graphics-sw/xgl/lib/libxgl.so",
    NULL
};

#define xgl_close                 (*dl_xg.xgl_close)
#define xgl_context_flush         (*dl_xg.xgl_context_flush)
#define xgl_context_new_frame     (*dl_xg.xgl_context_new_frame)
#define xgl_inquire               (*dl_xg.xgl_inquire)
#define xgl_multi_simple_polygon  (*dl_xg.xgl_multi_simple_polygon)
#define xgl_multipolyline         (*dl_xg.xgl_multipolyline)
#define xgl_multirectangle        (*dl_xg.xgl_multirectangle)
#define xgl_object_create         (*dl_xg.xgl_object_create)
#define xgl_object_destroy        (*dl_xg.xgl_object_destroy)
#define xgl_object_get            (*dl_xg.xgl_object_get)
#define xgl_object_set            (*dl_xg.xgl_object_set)
#define xgl_open                  (*dl_xg.xgl_open)
#define xgl_polygon               (*dl_xg.xgl_polygon)
#define xgl_transform_write       (*dl_xg.xgl_transform_write)
#define xgl_window_raster_resize  (*dl_xg.xgl_window_raster_resize)

#else /* F: the list */

F(void, xgl_close, (Xgl_sys_state))
F(void, xgl_context_flush, (Xgl_ctx, Xgl_flush_action))
F(void, xgl_context_new_frame, (Xgl_ctx))
F(Xgl_inquire *, xgl_inquire, (Xgl_sys_state, Xgl_obj_desc *))
F(void, xgl_multi_simple_polygon, (Xgl_ctx, Xgl_facet_flags,
                                   Xgl_facet_list *, Xgl_bbox *,
                                   Xgl_usgn32, Xgl_pt_list *))
F(void, xgl_multipolyline, (Xgl_ctx, Xgl_bbox *, Xgl_usgn32,
                            Xgl_pt_list *))
F(void, xgl_multirectangle, (Xgl_ctx, Xgl_rect_list *))
F(Xgl_object, xgl_object_create, (Xgl_sys_state, Xgl_obj_type,
                                  Xgl_obj_desc *, ...))
F(void, xgl_object_destroy, (Xgl_object))
F(void, xgl_object_get, (Xgl_object, Xgl_attribute, void *))
F(void, xgl_object_set, (Xgl_object, ...))
F(Xgl_sys_state, xgl_open, (Xgl_attribute, ...))
F(void, xgl_polygon, (Xgl_ctx, Xgl_facet_type, Xgl_facet *, Xgl_bbox *,
                      Xgl_usgn32, Xgl_pt_list *))
F(void, xgl_transform_write, (Xgl_trans, void *))
F(void, xgl_window_raster_resize, (Xgl_win_ras))

#endif /* F */
