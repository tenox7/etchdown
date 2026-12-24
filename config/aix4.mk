# config/aix4.mk - AIX 4.x (and 5.x) on POWER/PowerPC, gcc, X11R6 +
# Motif 1.2 from the AIXwindows filesets (/usr/include/Xm,
# /usr/lib/libXm.a).  OGLDEFS, OGLLIBS: config/aixgl.mk (OpenGL:
# aix4gl); IGLDEFS, IGLLIBS: config/aixigl.mk (IBM GL 3.2: aix4igl);
# both, loaded at run time: config/dl.mk (aix4dl).

PLATFORM = aix4
CC       = gcc
DEFS     = -DOC_AIX4 -D_ALL_SOURCE $(OGLDEFS) $(IGLDEFS) $(DLDEFS)
# no fused multiply-add: the same rounding as the other platforms
# (linux.mk: -ffp-contract=off; gcc before 4.6 spells it this way)
OPT      = -O -mno-fused-madd
WARN     = -Wall
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) $(IGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
