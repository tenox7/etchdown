# config/xgl.mk - Sun XGL faces (src/render/r_xgl.c), after
# config/solaris2.mk: "make solaris2xgl" (and in solaris2dl, with
# OpenGL: src/render/r_gl2.c).  For the boards Sun's OpenGL only draws
# on with the CPU: GX, TurboGX (cgsix) and SX (cgfourteen).  Needs
# XGL's header files (SUNWxglh) to build and its library (SUNWxglrt) to
# draw; Solaris 8 and later have neither.  gcc can't read Sun's xgl.h
# (a backslash and a space end a line of its #error): XGLHDR is a copy
# without them, made here, and XGLINC puts it first.
XGLDEFS  = -DED_HAVE_XGL -DSUNXGL_WARNING_DISABLE
XGLHOME  = /opt/SUNWits/Graphics-sw/xgl
XGLSRC   = /usr/openwin/include/xgl
XGLINC   = -isystem xglinc
XGLHDR   = xglinc/xgl/xgl.h
XGLLIBS  = -L$(XGLHOME)/lib -R$(XGLHOME)/lib -lxgl

$(XGLHDR): $(XGLSRC)/xgl.h
	mkdir -p xglinc/xgl
	cp $(XGLSRC)/xgl_data.h $(XGLSRC)/xgl_ops.h $(XGLSRC)/xgl_compat.h \
	    xglinc/xgl
	sed 's/\\  *$$//' $(XGLSRC)/xgl.h > $(XGLHDR)
