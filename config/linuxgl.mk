# config/linuxgl.mk - OpenGL faces (src/render/r_ogl.c) with Mesa's
# libGL and libGLU, after config/linux.mk: "make linuxgl", "make
# linuxdl".  On by itself only where the board draws: -gl forces it.
# After config/macx11.mk: "make macx11gl", XQuartz's libGL and libGLU.
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
