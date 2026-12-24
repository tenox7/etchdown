# config/osf1.mk - DEC OSF/1 3.x, Digital UNIX 4.x, Tru64 5.x on Alpha
# (LP64), DEC cc, X11 + Motif.  -ieee: infinities and NaNs do not trap
# (Digital UNIX 4 and later; OSF/1 3.2 cc has no IEEE mode and passes
# the flag on to ld, so there a divide by zero traps).  -Olimit: the big
# test functions get optimized too.  With gcc:
#   make -f build.mk CC=gcc OPT='-O -mieee' WARN=-Wall all
# OGLDEFS, OGLLIBS: config/osfgl.mk (OpenGL: osf1gl; loaded at run
# time: osf1dl).  dlopen() is in libc.
PLATFORM = osf1
CC       = cc
DEFS     = -DOC_OSF1 $(OGLDEFS) $(DLDEFS)
OPT      = -O -ieee -Olimit 2000
WARN     = -std1
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm
LDFLAGS  =
