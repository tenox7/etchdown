# config/osfgl.mk - OpenGL faces (src/render/r_ogl.c) with the OpenGL
# of Tru64 UNIX 5.x (subsets OSFOPENGL, OSFOPENGLDEV) or of Open3D on
# Digital UNIX 4, after config/osf1.mk: "make osf1gl", "make osf1dl".
# On by itself only where the board draws: -gl forces it.
OGLDEFS  = -DED_HAVE_OGL
OGLLIBS  = -lGLU -lGL
