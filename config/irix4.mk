# config/irix4.mk - IRIX 4.0.x on MIPS, SGI cc (IDO 4.1), X11R4 +
# Motif 1.1.  As irix5.mk; -lPW: Motif 1.1's libXm uses regcmp() and
# regex().  ui/xmcompat.h covers the Motif 1.2 names.  IGLDEFS,
# IGLLIBS, IGLLIB: config/irisgl.mk (irix4gl).
PLATFORM = irix4
CC       = cc
DEFS     = -DOC_IRIX4 $(IGLDEFS)
OPT      = -O -Olimit 3000
WARN     = -xansi
XINC     =
XLIBDIR  =
XLIBS    = $(IGLLIBS) -lXm -lXt -lX11 -lPW
SYSLIBS  = -lm
LDFLAGS  =
IGLLIB   = -lgl_s
