/*
 * demoscn.h - the demo scenes (testscn.h lists them): a house, a
 * village, a castle, a chess set, a twisted vase and a gear set.  All
 * are made here by code, from boxes, profiles and Push/Pull, so they
 * are EtchDown's own work: no model files from elsewhere.  Parts that
 * repeat are components, other parts groups, as a SketchUp user makes
 * them; colors are materials.  IRIX builds have one more: the SGI logo
 * ("sgi"; ED_SGI_LOGO in ed_port.h).
 */
#ifndef ED_DEMOSCN_H
#define ED_DEMOSCN_H

#include "doc/model.h"

/* Build the named demo scene into m (empty it first: ed_md_new).
   Returns 0 if the name is not a demo scene. */
int ed_ds_build(ed_model *m, const char *name);

#endif
