/*
 * speed.h - which of the drivers in this binary (OpenGL, PHIGS, PEX)
 * draws faces faster here than the CPU, if any.  Each draws some frames
 * of a house in a process of its own (some 3D libraries end the process
 * when they fail), once for each display; $HOME/.etchdown/speed keeps
 * the answer.
 */
#ifndef ED_SPEED_H
#define ED_SPEED_H

#include "ui/app.h"

/* For the drivers in ED_HW_AUTO: the fastest stays, the others go to
   ED_HW_OFF.  With no answer (no test could run) all stay.  again: also
   when there is an answer from before. */
void ed_speed_pick(ed_app *a, int again);

/* A test process, "etchdown -speedchild cpu|gl|phigs|pex": draws, and
   prints its result for ed_speed_pick.  Returns the exit status. */
int  ed_speed_child(const char *display, const char *what);

/* Where a 3D library is loaded at run time and that must be before the
   display opens, for one driver a process (ED_DL_EARLY: HP-UX).
   ed_speed_early, before the display opens: load the library of the
   driver the command line names (-gl, -phigs, -pex, or -dl NAME from
   ed_speed_settle); a->early is that driver.  ed_speed_settle, after
   ed_speed_pick: the loaded driver is the only one that can draw; if
   none is loaded and one is to draw, the program starts again as
   "etchdown ... -dl NAME" (once).  Elsewhere both do nothing: a
   driver's first use loads its library. */
void ed_speed_early(ed_app *a);
void ed_speed_settle(ed_app *a);

#endif
