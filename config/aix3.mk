# config/aix3.mk - AIX 3.2 on POWER/PowerPC, gcc 2.x, X11R5 + Motif 1.2
# from AIXwindows.  As aix4.mk, but gcc 2.7 has no -mno-fused-madd (the
# typed-size code is safe without it).  OGLDEFS, OGLLIBS: config/aixgl.mk
# (OpenGL: aix3gl); IGLDEFS, IGLLIBS: config/aixigl.mk (IBM GL 3.2:
# aix3igl); both, loaded at run time: config/dl.mk (aix3dl).
PLATFORM = aix3
CC       = gcc
# ED_NEED_DECLS: the headers lack gettimeofday() and fsync()
DEFS     = -DOC_AIX3 -D_ALL_SOURCE -DED_NEED_DECLS $(OGLDEFS) $(IGLDEFS) \
           $(DLDEFS)
OPT      = -O
WARN     = -Wall
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) $(IGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
