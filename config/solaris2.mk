# config/solaris2.mk - Solaris 7 and later (SunOS 5.7+) on SPARC, gcc.
# X11 in /usr/openwin, Motif 2.1 from CDE in /usr/dt.  -R: the run
# path, so the program finds the libraries without LD_LIBRARY_PATH.
# -isystem: the system headers' #pragma ident warns in gcc.
# OGLDEFS, OGLLIBS: config/solgl.mk ("make solaris2gl").
# XGLDEFS, XGLINC, XGLLIBS: config/xgl.mk ("make solaris2xgl").

PLATFORM = solaris2
CC       = gcc
DEFS     = -DOC_SOLARIS -D__EXTENSIONS__ $(OGLDEFS) $(XGLDEFS) $(DLDEFS)
OPT      = -O
WARN     = -Wall
XINC     = $(XGLINC) -isystem /usr/dt/include \
           -isystem /usr/openwin/include
XLIBDIR  = -L/usr/dt/lib -L/usr/openwin/lib \
           -R/usr/dt/lib -R/usr/openwin/lib
XLIBS    = $(OGLLIBS) $(XGLLIBS) -lXm -lXt -lXext -lX11
SYSLIBS  = -lsocket -lnsl -lm $(DLSYS)
LDFLAGS  =
# for config/dl.mk: dlopen()
DLLIB    = -ldl
