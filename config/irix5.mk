# config/irix5.mk - IRIX 5.x on MIPS, SGI cc (IDO), X11R5/R6 +
# Motif 1.2 (the IDO development headers: x_dev, motif_dev).  -Olimit:
# the big test functions get optimized too.  -xansi, not -ansi: -ansi
# hides hypot() and others, and cc then takes them as int functions.
# OGLDEFS, OGLLIBS, IGLLIB: config/irisgl.mk (irix5gl).
PLATFORM = irix5
CC       = cc
DEFS     = -DOC_IRIX5 $(OGLDEFS) $(DLDEFS)
OPT      = -O -Olimit 3000
WARN     = -xansi
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
IGLLIB   = -lgl
