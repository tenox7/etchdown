/*
 * etd.h - the native model file, .etd (ARCHITECTURE 9.1).
 *
 * Text, one record a line, words separated by blanks; '#' starts a
 * comment line.  Numbers are written in the fewest digits that read back
 * as the same double (at most 17), so a model reopens bit for bit.
 *
 *   ETCHDOWN 1                       format (a newer major one is refused)
 *   units mm 1                     display units and decimals
 *   tolerance 0.001                merge tolerance, mm
 *   camera tx ty tz yaw pitch dist fov ortho
 *   sets 2                         entity sets: 0 the model, then groups
 *   set 0                          the records below go into set 0
 *   v 1 0 0 0                      vertex: id x y z (mm)
 *   c 1 circle cx cy cz nx ny nz xx xy xz r sweep segments
 *   e 1 2 soft curve 1             edge: vertex ids, then flags
 *   f nx ny nz d outer 1 2 3 4 hole 5 6 7   face: plane, loops of
 *                                  vertex ids (outer counterclockwise
 *                                  about n); "mat k" may follow d
 *   g line px py pz dx dy dz       guide line; "g point px py pz"
 *   dim v 1 p x y z off ox oy oz   dimension: each end a vertex id or a
 *                                  point, then the offset of its line
 *   sect px py pz nx ny nz active  section plane (in the root set):
 *                                  a point, the normal; "active": it
 *                                  cuts the picture
 *   i set 1 m00 .. m23 hidden      instance of set 1: 3 x 4 transform
 *   mesh                           the set is a mesh (Import as Mesh):
 *                                  its shape is not checked; format 2
 *   end
 *
 * Edges a face needs but the file lacks are made.  Unknown records are
 * skipped (and counted), so a newer file of the same format opens with
 * a warning.  A file is read twice: into a scratch model, which must
 * pass every check of the kernel, and only then into the real one.
 */
#ifndef ED_ETD_H
#define ED_ETD_H

#include "doc/model.h"
#include "view/camera.h"

#define ED_ETD_FORMAT 2         /* 2: a set may be a mesh */

typedef struct {
    int       has_cam;      /* the file held a camera: in cam */
    ed_camera cam;          /* target, yaw, pitch, dist, fov, ortho */
    int       skipped;      /* unknown records */
    int       line;         /* the line of the error, 0 none */
    char      err[200];     /* why it failed */
} ed_etdinfo;

/* m (and cam, may be NULL) as .etd text, added to b.  Only the sets
   the model uses are written. */
void ed_etd_write(ed_model *m, const ed_camera *cam, ed_sbuf *b);

/* Replace m by the model in text (len bytes).  1, or 0 with the reason
   in inf->err and m untouched.  Undo starts empty. */
int  ed_etd_read(ed_model *m, const char *text, size_t len,
                 ed_etdinfo *inf);

/* the shortest text that reads back as x (into buf, 32 bytes or more) */
void ed_etd_num(double x, char *buf);

#endif
