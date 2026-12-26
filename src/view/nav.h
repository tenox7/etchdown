/*
 * nav.h - camera moves for navigation and the Camera menu (UX_SPEC 3,
 * ARCHITECTURE 6.1).  Pure math: no X.  Call ed_cam_update() first so
 * the derived fields match the viewport.
 */
#ifndef ED_NAV_H
#define ED_NAV_H

#include "math/bbox.h"
#include "view/camera.h"

enum {
    ED_VIEW_ISO, ED_VIEW_TOP, ED_VIEW_FRONT, ED_VIEW_RIGHT,
    ED_VIEW_BACK, ED_VIEW_LEFT, ED_VIEW_BOTTOM, ED_VIEW_COUNT
};

/* Pan by a mouse move of (dx, dy) pixels: the scene follows the mouse. */
void ed_nav_pan(ed_camera *c, double dx, double dy);
/* The same for a point at depth d (from ed_nav_grab_depth): it moves
   with the pointer; d 0: the target's depth. */
void ed_nav_pan_at(ed_camera *c, double dx, double dy, double d);

/* Zoom by factor (< 1 = in) about the world point p: p keeps its place
   on the screen. */
void ed_nav_zoom_about(ed_camera *c, ed_v3 p, double factor);

/* Zoom so the pixel rectangle fills the view. */
void ed_nav_zoom_window(ed_camera *c, double x0, double y0,
                        double x1, double y1);

/* Zoom Extents: keep the direction, fit the points v[0..n-1] with a
   small margin and center them on the screen. */
void ed_nav_fit_pts(ed_camera *c, const ed_v3 *v, int n);

/* The same for the 8 corners of a box. */
void ed_nav_fit(ed_camera *c, const ed_box *b);

/* Standard view: sets the direction only; target and distance stay. */
void ed_nav_std(ed_camera *c, int view);

/* Pan so p is at the center of the view and is the orbit target. */
void ed_nav_recenter(ed_camera *c, ed_v3 p);

/* Camera between a (t = 0) and b (t = 1): the shortest way round in yaw,
   distance on a log scale.  The projection is b's. */
void ed_nav_lerp(ed_camera *r, const ed_camera *a, const ed_camera *b,
                 double t);

/* The model point under pixel (sx, sy): the nearest edge within aperture
   pixels (e holds ne vertex-index pairs into v), else the ground plane
   in front of the eye.  Returns 1 for an edge, 2 for the ground, 0 if
   neither (out is then the point at the target's depth). */
int ed_nav_pick(const ed_camera *c, const ed_v3 *v, const int *e, int ne,
                double sx, double sy, double aperture, ed_v3 *out);

/* The depth of what a pan started at pixel (sx, sy) takes hold of: an
   edge or the face point *face (NULL: none) the caller found there,
   else the ground; 0: none, or a parallel view. */
double ed_nav_grab_depth(const ed_camera *c, const ed_v3 *v, const int *e,
                         int ne, double sx, double sy, double aperture,
                         const ed_v3 *face);

#endif
