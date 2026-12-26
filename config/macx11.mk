# config/macx11.mk - macOS with X11 (a dev host, not a target platform):
# "make macx11".  XQuartz's X libraries (/opt/X11) and Homebrew's Motif
# (openmotif) linked in from its libXm.a and libXp.a, so the program
# has one libX11.
# It shows on XQuartz or on Xsdl.  "make macx11gl": OpenGL faces with
# XQuartz's libGL; on Xsdl with LIBGL_ALWAYS_INDIRECT=1 the Mac's
# graphics board draws them.
PLATFORM = darwin
CC       = cc
MOTIF    = /opt/homebrew/opt/openmotif
JPEG     = /opt/homebrew/opt/jpeg-turbo
XP       = /opt/homebrew/opt/libxp
DEFS     = -DOC_DARWIN $(OGLDEFS) $(DLDEFS)
OPT      = -O2 -g -ffp-contract=off
WARN     = -std=c89 -pedantic -Wall -Wextra -Wdeclaration-after-statement
XINC     = -isystem /opt/X11/include -isystem $(MOTIF)/include \
           -isystem $(XP)/include
XLIBDIR  = -L/opt/X11/lib
XLIBS    = $(OGLLIBS) $(MOTIF)/lib/libXm.a $(XP)/lib/libXp.a \
           $(JPEG)/lib/libjpeg.a -lXmu -lXft -lXrender -lfontconfig \
           -lfreetype -lpng -lXt -lXext -lX11 -lXau -liconv
SYSLIBS  = -lm $(DLSYS)
LDFLAGS  = -Wl,-headerpad_max_install_names    # room for mkapp.sh
DLLIB    =
