/*
 * meshin.h - OBJ and 3MF import (ARCHITECTURE 9.2), into plain
 * triangles as stlin.h's.  OBJ: v and f lines; a face of more than 3
 * corners is cut into triangles.  3MF: the model part of the ZIP
 * package (stored or deflated), its objects, components and build
 * items with their transforms, parts in other files (the production
 * extension's path), its unit.  No X.
 */
#ifndef ED_MESHIN_H
#define ED_MESHIN_H

#include <stddef.h>

enum { ED_MK_STL, ED_MK_OBJ, ED_MK_3MF };

/* What a file is: by its first bytes (a ZIP package is 3MF), else by
   its name's ending (.obj), else STL. */
int  ed_mesh_kind(const char *data, size_t len, const char *path);

/* As ed_stl_parse.  mm: the length of one OBJ unit; yup: its Y axis is
   up (else Z), as the OBJ export writes it. */
long ed_obj_parse(const char *data, size_t len, double mm, int yup,
                  double **tri, char *err, size_t esz);
long ed_3mf_parse(const char *data, size_t len, double **tri, char *err,
                  size_t esz);

/* Any of the three, as ed_mesh_kind says. */
long ed_mesh_parse(const char *data, size_t len, const char *path,
                   double obj_mm, int obj_yup, double **tri, char *err,
                   size_t esz);

#endif
