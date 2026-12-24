# config/hpux9.mk - HP-UX 9.x on PA-RISC, gcc 2.x/3.x, X11R5 + Motif 1.2.
# Edit XINC/XLIBDIR if this machine keeps X or Motif somewhere else.

PLATFORM = hpux9
CC       = gcc
# _HPUX_SOURCE exposes the HP-UX/BSD declarations the X11R5 headers need.
# PEXDEFS, PEXLIBS, PEXSYS: set by config/pex.mk ("make hpux9pex");
# PHDEFS, PHLIBS, PHSYS: by config/phigs9.mk ("make hpux9phigs");
# DLDEFS, DLSYS, DLLDF: by config/dl.mk ("make hpux9dl": both, loaded
# at run time).
DEFS     = -DOC_HPUX9 -D_HPUX_SOURCE -DED_HAVE_XSHM $(PEXDEFS) $(PHDEFS) \
           $(DLDEFS)
OPT      = -O
WARN     = -Wall
# -isystem, not -I: HP's X11R5 Xlib.h and Xutil.h declare about 180
# functions with no return type, and with -I each one is a -Wall warning
# ("type defaults to int") in every file that includes them.
XINC     = -isystem /usr/include/X11R5 -isystem /usr/include/Motif1.2
XLIBDIR  = -L/usr/lib/X11R5 -L/usr/lib/Motif1.2
XLIBS    = $(PEXLIBS) $(PHLIBS) -lXm -lXt $(DLX) -lXext -lX11
# If the link fails on regcmp/regex, this Motif wants libPW:
#SYSLIBS = -lPW -lm
SYSLIBS  = -lm $(PEXSYS) $(PHSYS) $(DLSYS)
LDFLAGS  = $(DLLDF)
# for config/dl.mk: shl_load() (DLLIB).  A library that the program
# loads takes functions from the program: -E gives it all of them, and
# -u puts those in that HP's PEX, PHIGS and Starbase call but the
# program may not: from libm.a and, for PHIGS, from libXi.a (DLXLIBS,
# in the program's own link only: the test programs have no X; never
# libXi.sl, which not every machine has).
DLLIB    = -ldld
DLEXPORT = -Wl,-E -Wl,-u,acos -Wl,-u,asin -Wl,-u,atan -Wl,-u,atan2 \
           -Wl,-u,ceil -Wl,-u,cos -Wl,-u,fabs -Wl,-u,floor -Wl,-u,fmod \
           -Wl,-u,log -Wl,-u,pow -Wl,-u,sin -Wl,-u,sqrt -Wl,-u,tan
DLXLIBS  = -Wl,-u,XListInputDevices -Wl,-u,XFreeDeviceList \
           -Wl,-a,archive -lXi -Wl,-a,default
