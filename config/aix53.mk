# config/aix53.mk - AIX 5.3, 6.1 and 7.x on POWER, gcc 4.6 or later,
# X11R6 + Motif 2.1 from the AIXwindows filesets (X11.adt.motif and
# X11.adt.ext, on the install DVD).  As config/aix4.mk, but gcc 4.6
# and later spell "no fused multiply-add" -ffp-contract=off.
# OGLDEFS, OGLLIBS: config/aixgl.mk ("make aix53gl").

PLATFORM = aix53
CC       = gcc
DEFS     = -DOC_AIX4 -DOC_AIX53 -D_ALL_SOURCE $(OGLDEFS) $(DLDEFS)
OPT      = -O -ffp-contract=off
WARN     = -Wall
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm $(DLSYS)
LDFLAGS  =
# for config/dl.mk: dlopen()
DLLIB    = -ldl
