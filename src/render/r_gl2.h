/*
 * r_gl2.h - OpenGL and IRIS GL in one program (r_gl2.c).
 *
 * r_ogl.c (OpenGL) and r_igl.c (IRIS GL, IBM's GL) both have r_ogl.h's
 * calls; so has r_xgl.c (Sun's XGL), which then takes IRIS GL's place.
 * In a program built with both (ED_HAVE_OGL and ED_HAVE_IGL or
 * ED_HAVE_XGL)
 * each driver's calls get names of their own: a file sets ED_GL2_AS to
 * 1 (OpenGL: ed_o1_...) or 2 (IRIS GL: ed_o2_...) and includes this
 * file, then r_ogl.h.  ED_GL2_AS 0 takes the names back.  r_gl2.c has
 * the ed_og_ calls then, and hands each one to the driver that draws.
 *
 * No guard: r_gl2.c includes the file once for each set of names.
 */
#if ED_GL2_AS == 1
#define ed_ogl       ed_o1gl
#define ed_og_visual ed_o1_visual
#define ed_og_open   ed_o1_open
#define ed_og_load   ed_o1_load
#define ed_og_there  ed_o1_there
#define ed_og_prefer ed_o1_prefer
#define ed_og_name   ed_o1_name
#define ed_og_info   ed_o1_info
#define ed_og_soft   ed_o1_soft
#define ed_og_colors ed_o1_colors
#define ed_og_paints ed_o1_paints
#define ed_og_quick  ed_o1_quick
#define ed_og_begin  ed_o1_begin
#define ed_og_band   ed_o1_band
#define ed_og_faces  ed_o1_faces
#define ed_og_polys  ed_o1_polys
#define ed_og_lines  ed_o1_lines
#define ed_og_end    ed_o1_end
#define ed_og_read   ed_o1_read
#define ed_og_close  ed_o1_close
#elif ED_GL2_AS == 2
#define ed_ogl       ed_o2gl
#define ed_og_visual ed_o2_visual
#define ed_og_open   ed_o2_open
#define ed_og_load   ed_o2_load
#define ed_og_there  ed_o2_there
#define ed_og_prefer ed_o2_prefer
#define ed_og_name   ed_o2_name
#define ed_og_info   ed_o2_info
#define ed_og_soft   ed_o2_soft
#define ed_og_colors ed_o2_colors
#define ed_og_paints ed_o2_paints
#define ed_og_quick  ed_o2_quick
#define ed_og_begin  ed_o2_begin
#define ed_og_band   ed_o2_band
#define ed_og_faces  ed_o2_faces
#define ed_og_polys  ed_o2_polys
#define ed_og_lines  ed_o2_lines
#define ed_og_end    ed_o2_end
#define ed_og_read   ed_o2_read
#define ed_og_close  ed_o2_close
#else
#undef ed_ogl
#undef ed_og_visual
#undef ed_og_open
#undef ed_og_load
#undef ed_og_there
#undef ed_og_prefer
#undef ed_og_name
#undef ed_og_info
#undef ed_og_soft
#undef ed_og_colors
#undef ed_og_paints
#undef ed_og_quick
#undef ed_og_begin
#undef ed_og_band
#undef ed_og_faces
#undef ed_og_polys
#undef ed_og_lines
#undef ed_og_end
#undef ed_og_read
#undef ed_og_close
#endif
#undef ED_GL2_AS
