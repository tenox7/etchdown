# config/rules.mk - shared build rules.  The top-level Makefile appends
# this to config/<platform>.mk, which defines CC, DEFS, OPT, WARN, XINC,
# XLIBDIR, XLIBS, SYSLIBS and LDFLAGS.
#
# New source files: add the object to the right list below by hand.

CFLAGS = $(OPT) $(WARN) $(DEFS) -Isrc $(XINC)

PORT_O = src/port/snprintf.o src/port/str.o src/port/endian.o \
         src/port/mem.o src/port/time.o src/port/sbuf.o src/port/file.o \
         src/port/dl.o
MATH_O = src/math/vec.o src/math/mat.o src/math/plane.o src/math/bbox.o \
         src/math/pred.o src/math/seg.o
GEOM_O = src/geom/brep.o src/geom/weld.o src/geom/insert.o \
         src/geom/facefind.o src/geom/erase.o src/geom/validate.o \
         src/geom/dump.o src/geom/fquery.o src/geom/shape.o \
         src/geom/pushpull.o src/geom/xform.o \
         src/geom/clone.o src/geom/fold.o src/geom/tri.o \
         src/geom/solid.o src/geom/follow.o src/geom/csg.o \
         src/geom/section.o src/geom/text3d.o
DOC_O  = src/doc/undo.o src/doc/model.o src/doc/outline.o \
         src/doc/printer.o src/doc/solidop.o \
         src/doc/material.o
IO_O   = src/io/etd.o src/io/export.o src/io/autosave.o src/io/zip.o \
         src/io/stlin.o src/io/pcheck.o src/io/inflate.o src/io/meshin.o
VCB_O  = src/vcb/parse.o src/vcb/format.o src/cmd/cmd.o src/cmd/icon.o \
         src/cmd/bind.o
VIEW_O = src/view/camera.o src/view/nav.o src/view/pick.o \
         src/view/dimline.o src/infer/infer.o
SCN_O  = src/render/wmesh.o src/render/testscn.o src/render/scene.o \
         src/render/msnap.o src/render/r_soft.o src/render/demoscn.o \
         src/render/tiles.o src/render/painter.o src/render/bsp.o \
         src/render/glview.o
TOOL_O = src/tool/tool.o src/tool/select.o src/tool/line.o \
         src/tool/eraser.o src/tool/rect.o src/tool/circle.o \
         src/tool/arc.o src/tool/pushtool.o src/tool/xsel.o \
         src/tool/move.o src/tool/rotate.o src/tool/tape.o \
         src/tool/info.o src/tool/scale.o src/tool/protract.o \
         src/tool/offset.o src/tool/paste.o src/tool/bed.o \
         src/tool/followme.o src/tool/solidtl.o src/tool/bucket.o \
         src/tool/dimtool.o src/tool/secttool.o src/tool/arcs.o
REND_O = src/render/xcolor.o src/render/r_xwire.o src/render/r_pex.o \
         src/render/r_ogl.o src/render/r_igl.o src/render/r_gl2.o \
         src/render/r_xgl.o src/render/r_phigs.o src/render/overlay.o
UI_O   = src/ui/main.o src/ui/app.o src/ui/mainwin.o src/ui/cmdtab.o \
         src/ui/viewport.o src/ui/toolbar.o src/ui/files.o \
         src/ui/visual.o src/ui/probe.o src/ui/inspect.o src/ui/comps.o \
         src/ui/outln.o src/ui/tags.o src/ui/printer.o src/ui/textdlg.o \
         src/ui/matwin.o src/ui/speed.o src/ui/ndof.o src/ui/m3d.o \
         src/ui/prefs.o src/ui/pages.o src/ui/keys.o \
         src/ui/keyspage.o src/ui/gfxinfo.o

# CORE_O must never need X: the unit tests link it without X libraries.
CORE_O = $(PORT_O) $(MATH_O) $(GEOM_O) $(DOC_O) $(IO_O) $(VCB_O) \
         $(VIEW_O) $(SCN_O) $(TOOL_O)
APP_O  = $(CORE_O) $(REND_O) $(UI_O)
TEST_O = tests/tmain.o tests/t_port.o tests/t_math.o tests/t_view.o \
         tests/t_scene.o tests/t_geom.o tests/t_doc.o tests/t_vcb.o tests/t_bind.o \
         tests/t_tool.o tests/t_model.o tests/t_group.o tests/t_icon.o \
         tests/t_soft.o tests/t_io.o tests/t_solid.o \
         tests/t_print.o tests/t_csg.o tests/t_mat.o tests/t_paint.o \
         tests/t_bsp.o tests/t_sect.o tests/t_text.o
FUZZ_O = tests/fuzz.o
DRIVE_O = tests/drive.o

ICONS  = src/ui/icons/arc.xpm src/ui/icons/back.xpm \
         src/ui/icons/circle.xpm src/ui/icons/eraser.xpm \
         src/ui/icons/front.xpm src/ui/icons/group.xpm \
         src/ui/icons/hidden.xpm src/ui/icons/iso.xpm \
         src/ui/icons/left.xpm src/ui/icons/line.xpm \
         src/ui/icons/move.xpm src/ui/icons/offset.xpm \
         src/ui/icons/orbit.xpm src/ui/icons/pan.xpm \
         src/ui/icons/polygon.xpm src/ui/icons/previous.xpm \
         src/ui/icons/protract.xpm src/ui/icons/pushpull.xpm \
         src/ui/icons/rect.xpm src/ui/icons/right.xpm \
         src/ui/icons/rotate.xpm src/ui/icons/scale.xpm \
         src/ui/icons/select.xpm src/ui/icons/shaded.xpm \
         src/ui/icons/mono.xpm src/ui/icons/xray.xpm \
         src/ui/icons/bucket.xpm \
         src/ui/icons/tape.xpm src/ui/icons/top.xpm \
         src/ui/icons/wire.xpm src/ui/icons/zoom.xpm \
         src/ui/icons/zoomext.xpm src/ui/icons/zoomwin.xpm \
         src/ui/icons/new.xpm src/ui/icons/open.xpm \
         src/ui/icons/save.xpm src/ui/icons/cut.xpm \
         src/ui/icons/copy.xpm src/ui/icons/paste.xpm \
         src/ui/icons/erase.xpm src/ui/icons/undo.xpm \
         src/ui/icons/redo.xpm src/ui/icons/parallel.xpm \
         src/ui/icons/persp.xpm src/ui/icons/dimens.xpm \
         src/ui/icons/section.xpm src/ui/icons/arcc.xpm \
         src/ui/icons/arc3.xpm

HDRS = src/port/ed_types.h src/port/ed_port.h src/math/vec.h \
       src/math/mat.h src/math/plane.h src/math/bbox.h \
       src/math/pred.h src/math/seg.h src/geom/brep.h src/geom/gops.h \
       src/geom/solid.h src/geom/csg.h src/doc/solidop.h \
       src/doc/material.h \
       src/doc/undo.h src/doc/model.h src/io/etd.h src/io/export.h \
       src/io/pcheck.h src/io/zip.h src/io/stlin.h src/io/inflate.h \
       src/io/meshin.h \
       src/io/autosave.h \
       src/vcb/vcb.h src/cmd/cmd.h src/cmd/bind.h \
       src/cmd/icon.h src/ui/toolbar.h \
       src/view/camera.h src/view/nav.h src/view/pick.h \
       src/view/dimline.h src/geom/section.h src/geom/text3d.h \
       src/infer/infer.h src/tool/tool.h src/render/msnap.h \
       src/render/backend.h \
       src/render/wmesh.h src/render/testscn.h src/render/scene.h \
       src/render/demoscn.h src/render/tiles.h \
       src/render/xcolor.h src/render/r_xwire.h src/render/r_soft.h \
       src/render/r_pex.h src/render/r_ogl.h src/render/glview.h \
       src/render/r_phigs.h src/render/painter.h src/render/bsp.h \
       src/render/overlay.h src/render/dl_ogl.h src/render/dl_pex.h \
       src/render/dl_phigs.h src/render/dl_igl.h src/render/r_gl2.h \
       src/render/dl_xgl.h \
       src/ui/app.h src/ui/viewport.h src/ui/visual.h src/ui/probe.h \
       src/ui/speed.h src/ui/ndof.h \
       tests/ed_test.h

.SUFFIXES: .c .o

all: etchdown edtest edfuzz eddrive

# no X: the unit tests, the fuzzer and the headless driver
headless: edtest edfuzz eddrive

etchdown: $(APP_O)
	$(CC) $(LDFLAGS) -o etchdown $(APP_O) $(XLIBDIR) $(XLIBS) $(SYSLIBS)

edtest: $(TEST_O) $(CORE_O)
	$(CC) $(LDFLAGS) -o edtest $(TEST_O) $(CORE_O) $(SYSLIBS)

edfuzz: $(FUZZ_O) $(CORE_O)
	$(CC) $(LDFLAGS) -o edfuzz $(FUZZ_O) $(CORE_O) $(SYSLIBS)

eddrive: $(DRIVE_O) $(CORE_O)
	$(CC) $(LDFLAGS) -o eddrive $(DRIVE_O) $(CORE_O) $(SYSLIBS)

test: edtest eddrive
	./edtest
	sh tests/drive.sh

$(APP_O) $(TEST_O) $(FUZZ_O) $(DRIVE_O): $(HDRS)
# (config/xgl.mk: the copy of Sun's xgl.h that gcc can read)
src/render/r_xgl.o: $(XGLHDR)
src/cmd/icon.o: $(ICONS)

.c.o:
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f etchdown edtest edfuzz eddrive $(APP_O) $(TEST_O) $(FUZZ_O) \
	      $(DRIVE_O) core
