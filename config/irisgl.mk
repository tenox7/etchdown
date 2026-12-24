# config/irisgl.mk - IRIS GL faces (src/render/r_igl.c), after
# config/irix4.mk or irix5.mk: "make irix4gl", "make irix5gl" (and in
# irix5dl, irix6dl, with OpenGL: src/render/r_gl2.c).  The
# platform's file names the library (IGLLIB).  On by itself only where
# the board draws (not the Indy's XL, nor the Indigo's Entry): -gl
# forces it.
IGLDEFS  = -DED_HAVE_IGL
IGLLIBS  = $(IGLLIB)
