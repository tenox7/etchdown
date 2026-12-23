# config/hpux10.mk - HP-UX 10.20 and 11.x on PA-RISC, gcc, X11R6 +
# Motif 1.2 (HP's own, in /usr/include/Motif1.2).  HP's ANSI C works
# too: make -f build.mk CC=c89 OPT='-O +Onolimit' WARN= \
#   XINC='-I/usr/include/X11R6 -I/usr/include/Motif1.2' all

# Faces by the graphics board: PEXDEFS, PEXINC, PEXLIBS, PEXSYS from
# config/pex.mk ("make hpux10pex"); OGLDEFS, OGLINC, OGLLIBS from
# config/hpgl.mk ("make hpux10gl"); PHDEFS, PHINC, PHLIBS, PHSYS from
# config/phigs.mk ("make hpux10phigs"); DLDEFS, DLSYS, DLLDF from
# config/dl.mk ("make hpux10dl": all three, loaded at run time).

PLATFORM = hpux10
CC       = gcc
DEFS     = -DOC_HPUX10 -D_HPUX_SOURCE $(PEXDEFS) $(OGLDEFS) $(PHDEFS) \
           $(DLDEFS)
OPT      = -O
WARN     = -Wall
XINC     = -isystem /usr/include/X11R6 -isystem /usr/include/Motif1.2 \
           $(PEXINC) $(OGLINC) $(PHINC)
XLIBDIR  = -L/usr/lib/X11R6 -L/usr/lib/Motif1.2
XLIBS    = $(PEXLIBS) $(OGLLIBS) $(PHLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lm $(PEXSYS) $(PHSYS) $(DLSYS)
LDFLAGS  = $(DLLDF)
# for config/dl.mk: shl_load(), and the program's own functions for the
# libraries it loads
DLLIB    = -ldld
DLEXPORT = -Wl,-E
