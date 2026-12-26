# EtchDown top-level Makefile.
#
#   make hpux9      build on HP-UX 9 with gcc
#   make hpux9pex   the same, with PEX 5.1 faces (needs the PEX5 files)
#   make hpux9phigs the same, with HP-PHIGS 3.0 faces
#   make hpux9dl    the same, with PEX and PHIGS faces: their libraries
#                   are loaded at run time, the program starts without
#   make hpux10     HP-UX 10.20 and 11.x, gcc
#   make hpux10pex  the same, with PEX 5.1 faces
#   make hpux10gl   the same, with OpenGL faces (HP's /opt/graphics/OpenGL)
#   make hpux10phigs  the same, with HP-PHIGS faces (/opt/graphics/phigs)
#   make hpux10dl   the same, with PEX, PHIGS and OpenGL faces, loaded
#                   at run time
#   make hpux11     HP-UX 11.x, 64-bit gcc (hppa64)
#   make hpux11gl   the same, with OpenGL faces (HP's /opt/graphics/OpenGL)
#   make hpux11dl   the same, OpenGL loaded at run time
#   make aix3       AIX 3.2, gcc 2.x
#   make aix3gl     the same, with OpenGL faces
#   make aix3igl    the same, with IBM GL 3.2 faces
#   make aix3dl     the same, with OpenGL and IBM GL faces, loaded at
#                   run time
#   make aix4       AIX 4.x and 5.x, gcc
#   make aix4gl     the same, with OpenGL faces
#   make aix4igl    the same, with IBM GL 3.2 faces
#   make aix4dl     the same, with OpenGL and IBM GL faces, loaded at
#                   run time
#   make aix53      AIX 5.3, 6.1, 7.x, gcc 4.6 or later
#   make aix53gl    the same, with OpenGL faces
#   make aix53dl    the same, OpenGL loaded at run time
#   make irix3      IRIX 3.3, gcc: no X11 there, so the tests only
#   make irix4      IRIX 4.0.x, SGI cc, Motif 1.1
#   make irix4gl    the same, with IRIS GL faces
#   make irix5      IRIX 5.x, SGI cc
#   make irix5gl    the same, with IRIS GL faces
#   make irix5dl    the same, OpenGL and IRIS GL loaded at run time
#   make irix6      IRIX 6.x, MIPSpro cc
#   make irix6gl    the same, with OpenGL faces
#   make irix6dl    the same, OpenGL and IRIS GL loaded at run time
#   make irix6dist  irix6gl, then its inst package,
#                   etchdown-irix-6.5-<v>.tardist
#   make osf1       OSF/1, Digital UNIX, Tru64 (Alpha), DEC cc
#   make osf1gl     the same, with OpenGL faces (Tru64 5.x)
#   make osf1dl     the same, OpenGL loaded at run time
#   make sunos4     SunOS 4.1, gcc, X11R6.3 and LessTif (config/sunos4.mk)
#   make solaris2   Solaris 7 and later (SPARC), gcc, CDE Motif
#   make solaris2gl the same, with OpenGL faces
#   make solaris2xgl the same, with Sun XGL faces (Solaris 2 and 7)
#   make solaris2dl the same, OpenGL and XGL loaded at run time (built
#                   on Solaris 7: needs the header files of both)
#   make linux      build on the Linux dev host
#   make linuxgl    the same, with OpenGL faces (Mesa)
#   make linuxdl    the same, OpenGL loaded at run time
#   make darwin     macOS dev host: no X, only edtest, edfuzz, eddrive
#   make macx11     macOS with XQuartz's X11 and Homebrew's Motif
#   make macx11gl   the same, with OpenGL faces (XQuartz's libGL)
#   make test       build and run the unit tests (after a platform build)
#   make clean
#
# Portable make only (ARCHITECTURE section 13): suffix rules, explicit
# object lists, no GNU extensions.  A platform target glues
# config/<platform>.mk in front of config/rules.mk into build.mk and runs
# make on that, so not even "include" is needed.

SHELL = /bin/sh

all:
	@echo "usage: make <platform>"
	@echo "       platforms: hpux9 hpux9pex hpux9phigs hpux9dl"
	@echo "                  hpux10 hpux10pex hpux10gl hpux10phigs"
	@echo "                  hpux10dl hpux11 hpux11gl hpux11dl"
	@echo "                  aix3 aix3gl aix3igl aix3dl"
	@echo "                  aix4 aix4gl aix4igl aix4dl"
	@echo "                  aix53 aix53gl aix53dl"
	@echo "                  irix4 irix4gl irix5 irix5gl irix5dl"
	@echo "                  irix6 irix6gl irix6dl irix6dist"
	@echo "                  sunos4 solaris2 solaris2gl solaris2xgl"
	@echo "                  solaris2dl"
	@echo "                  osf1 osf1gl osf1dl irix3"
	@echo "                  linux linuxgl linuxdl darwin macx11 macx11gl"
	@echo "       make test          (after a platform build)"
	@echo "       make clean"

hpux9 hpux10 hpux11 aix3 aix4 aix53 irix4 irix5 irix6 osf1 sunos4 \
    solaris2 linux:
	cat config/$@.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

hpux9pex hpux10pex:
	cat config/`basename $@ pex`.mk config/pex.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

hpux10gl hpux11gl:
	cat config/`basename $@ gl`.mk config/hpgl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

hpux9phigs:
	cat config/hpux9.mk config/phigs9.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

hpux10phigs:
	cat config/hpux10.mk config/phigs.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

irix6gl:
	cat config/irix6.mk config/irixgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

irix6dist: irix6gl
	sh irix/dist.sh

irix4gl irix5gl:
	cat config/`basename $@ gl`.mk config/irisgl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

aix3gl aix4gl aix53gl:
	cat config/`basename $@ gl`.mk config/aixgl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

solaris2gl:
	cat config/solaris2.mk config/solgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

solaris2xgl:
	cat config/solaris2.mk config/xgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

aix3igl aix4igl:
	cat config/`basename $@ igl`.mk config/aixigl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

# The 3D libraries loaded at run time (config/dl.mk): one program for
# every board of the platform.
hpux9dl:
	cat config/hpux9.mk config/pex.mk config/phigs9.mk config/dl.mk \
	    config/rules.mk > build.mk
	$(MAKE) -f build.mk all

hpux10dl:
	cat config/hpux10.mk config/pex.mk config/hpgl.mk config/phigs.mk \
	    config/dl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

hpux11dl:
	cat config/hpux11.mk config/hpgl.mk config/dl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

irix5dl irix6dl:
	cat config/`basename $@ dl`.mk config/irixgl.mk config/irisgl.mk \
	    config/dl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

aix3dl aix4dl:
	cat config/`basename $@ dl`.mk config/aixgl.mk config/aixigl.mk \
	    config/dl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

linuxgl:
	cat config/linux.mk config/linuxgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

macx11:
	cat config/macx11.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

macx11gl:
	cat config/macx11.mk config/linuxgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

osf1gl:
	cat config/osf1.mk config/osfgl.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk all

osf1dl:
	cat config/osf1.mk config/osfgl.mk config/dl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

linuxdl:
	cat config/linux.mk config/linuxgl.mk config/dl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

solaris2dl:
	cat config/solaris2.mk config/solgl.mk config/xgl.mk config/dl.mk \
	    config/rules.mk > build.mk
	$(MAKE) -f build.mk all

aix53dl:
	cat config/aix53.mk config/aixgl.mk config/dl.mk config/rules.mk \
	    > build.mk
	$(MAKE) -f build.mk all

irix3 darwin:
	cat config/$@.mk config/rules.mk > build.mk
	$(MAKE) -f build.mk headless

test:
	@if [ ! -f build.mk ]; then echo "build a platform first: make hpux9"; exit 1; fi
	$(MAKE) -f build.mk test

clean:
	$(MAKE) -f config/rules.mk clean
	rm -f build.mk etchdown-*.tardist
