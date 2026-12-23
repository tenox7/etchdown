# config/hpux11.mk - HP-UX 11.x on PA-RISC 2.0, 64-bit: gcc for hppa64
# (its bin directory on the PATH, e.g. /usr/local/pa20_64/bin), X11R6
# and Motif 2.1 from /usr/include and /usr/lib/pa20_64.
# OGLDEFS, OGLINC, OGLLIBS: set by config/hpgl.mk ("make hpux11gl");
# DLDEFS, DLSYS: by config/dl.mk ("make hpux11dl": OpenGL, loaded at
# run time).
# There is no 64-bit PEX or PHIGS: see config/hpux10.mk for them.

PLATFORM = hpux11
CC       = gcc
DEFS     = -DOC_HPUX10 -D_HPUX_SOURCE -DED_HAVE_XSHM $(OGLDEFS) $(DLDEFS)
OPT      = -O
WARN     = -Wall
XINC     = $(OGLINC)
XLIBDIR  = -L/usr/lib/pa20_64
XLIBS    = $(OGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm $(DLSYS)
LDFLAGS  =
GLSUB    = /pa20_64
# for config/dl.mk: dlopen()
DLLIB    = -ldl
