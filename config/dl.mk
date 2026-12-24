# config/dl.mk - the 3D libraries loaded at run time (src/port/dl.c),
# after the files of a platform and of its 3D drivers: "make hpux9dl",
# "make hpux10dl", "make hpux11dl", "make irix5dl", "make irix6dl",
# "make solaris2dl", "make aix3dl", "make aix4dl", "make aix53dl",
# "make osf1dl", "make linuxdl".  The program has the drivers but is
# not linked with their libraries: it starts without them, and draws by
# them where they are.  Their header files are still needed to build.
# The platform's file names what dl.c itself needs (DLLIB) and what
# the loaded libraries need of the program (DLEXPORT, DLXLIBS).
DLDEFS   = -DED_DL
DLSYS    = $(DLLIB)
DLLDF    = $(DLEXPORT)
DLX      = $(DLXLIBS)
PEXLIBS  =
PHLIBS   =
OGLLIBS  =
IGLLIBS  =
XGLLIBS  =
