# config/linux.mk - Linux dev host (extra platform), gcc + Motif 2.3.x.
# The strict flags here are the C89 gate for every other target.

PLATFORM = linux
CC       = gcc
# OpenGL (Mesa), to test r_ogl.c: make linux OGLDEFS=-DED_HAVE_OGL
# OGLLIBS='-lGLU -lGL'; loaded at run time (src/port/dl.c): make linux
# OGLDEFS=-DED_HAVE_OGL DLDEFS=-DED_DL DLSYS=-ldl
DEFS     = -DOC_LINUX -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=500 -DED_HAVE_XSHM \
           -DED_HAVE_SPNAV -DED_HAVE_XI $(OGLDEFS) $(DLDEFS)
OPT      = -O2 -g -ffp-contract=off
WARN     = -std=c89 -pedantic -Wall -Wextra -Wdeclaration-after-statement
XINC     =
XLIBDIR  =
XLIBS    = $(OGLLIBS) -lXm -lXt -lXi -lXext -lX11
SYSLIBS  = -lm $(DLSYS)
LDFLAGS  =
