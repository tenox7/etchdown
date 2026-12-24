# config/aixigl.mk - IRIS GL faces (src/render/r_igl.c) with IBM's GL
# 3.2 (libgl), after config/aix3.mk or aix4.mk: "make aix3igl", "make
# aix4igl".  GL 3.2 draws only on 3D boards (GTO, Gt4, GXT500, GXT800,
# GXT1000, ...), in a 24-bit TrueColor visual; the X server needs
# -x abx and -x mbx (AIX 4.3: -x dbe).
IGLDEFS  = -DED_HAVE_IGL
IGLLIBS  = -lgl
