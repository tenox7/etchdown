/*
 * dl_phigs.h - HP-PHIGS loaded at run time (cc -DED_DL): the functions
 * r_phigs.c calls, as pointers in one table, so that the program starts
 * on a machine without the libraries.
 *
 * For r_phigs.c alone, after <phigs.h>.  As dl_ogl.h: the file includes
 * itself for its list, and each function is declared again from its
 * line (a header that says something else is a compile error).
 * phigs.h gives some functions a short name by a macro (pclose_phigs is
 * pclph), and that is the name the library has: the names are taken
 * with the header's macros, the macros go, and then each name becomes
 * the table's pointer.  A new call in r_phigs.c needs a line in the
 * list, an #undef and a #define.
 */
#ifndef F

#include <stddef.h>

#define DL_STR1(x) #x
#define DL_STR(x)  DL_STR1(x)

static const char *const dl_ph_names[] = {
#define F(r, n, a) DL_STR(n),
#include "render/dl_phigs.h"
#undef F
    NULL
};

#define F(r, n, a) extern r n a;
#include "render/dl_phigs.h"
#undef F

#undef pclose_phigs
#undef pclose_struct
#undef pclose_ws
#undef pdel_struct
#undef pempty_struct
#undef pescape_u5
#undef pfill_area3
#undef pfill_area_set3_data
#undef pgse_u4
#undef pgse_u6
#undef pinq_colr_facs
#undef pinq_disp_space_size3
#undef pinq_hlhsr_mode
#undef pinq_hlhsr_mode_facs
#undef pinq_int_facs
#undef pinq_light_source_facs
#undef pinq_num_disp_pris
#undef pinq_phigs_facs
#undef pinq_sys_st
#undef pinq_view_facs
#undef pinq_ws_cat
#undef pinq_ws_st
#undef popen_phigs
#undef popen_struct
#undef popen_ws
#undef ppolyline_set3_colr
#undef ppost_struct
#undef predraw_all_structs
#undef pset_disp_upd_st
#undef pset_hlhsr_id
#undef pset_hlhsr_mode
#undef pset_int_colr
#undef pset_int_shad_method
#undef pset_int_style
#undef pset_int_style_ind
#undef pset_line_colr
#undef pset_linetype
#undef pset_linewidth
#undef pset_view_ind
#undef pset_view_rep3
#undef pset_ws_win3
#undef punpost_struct

struct dl_phigs {
#define F(r, n, a) r (*n) a;
#include "render/dl_phigs.h"
#undef F
};

static struct dl_phigs dl_ph;

static const size_t dl_ph_offs[] = {
#define F(r, n, a) offsetof(struct dl_phigs, n),
#include "render/dl_phigs.h"
#undef F
    0
};

/* the libraries (see ed_dl_bind), last-linked first (dl.c: on HP-UX
   each goes to the head of the search order).  The link line has PHIGS,
   then Starbase's X part before Starbase, then libXhp11 and libXi
   (config/phigs9.mk, phigs.mk); 10.20 and 11.x have them in
   /opt/graphics.  (HP-UX 9: libXi.a is in the program, hpux9.mk.) */
static const char *const dl_ph_libs[] = {
#ifdef OC_HPUX9
    "/usr/lib/X11R5/libXhp11.sl",
    "/usr/lib/libsb.sl",
    "/usr/lib/libsbdl.sl",
    "/usr/lib/libXwindow.sl",
    "/usr/lib/libphigs.sl",
#else
    "?/usr/lib/libXi.3|/usr/lib/libXi.2|/usr/lib/libXi.sl",
    "/usr/lib/libXhp11.3|/usr/lib/libXhp11.2|/usr/lib/libXhp11.sl",
    "/opt/graphics/common/lib/libhpgfx.3|"
    "/opt/graphics/common/lib/libhpgfx.2|"
    "/opt/graphics/common/lib/libhpgfx.1|"
    "/opt/graphics/common/lib/libhpgfx.sl",
    "/opt/graphics/common/lib/libdl.2|/opt/graphics/common/lib/libdl.1|"
    "/opt/graphics/common/lib/libdl.sl",
    "/opt/graphics/common/lib/libXwindow.2|"
    "/opt/graphics/common/lib/libXwindow.1|"
    "/opt/graphics/common/lib/libXwindow.sl",
    "/opt/graphics/phigs/lib/libphigs.2|/opt/graphics/phigs/lib/libphigs.1|"
    "/opt/graphics/phigs/lib/libphigs.sl",
#endif
    NULL
};

#define pclose_phigs           (*dl_ph.pclose_phigs)
#define pclose_struct          (*dl_ph.pclose_struct)
#define pclose_ws              (*dl_ph.pclose_ws)
#define pdel_struct            (*dl_ph.pdel_struct)
#define pempty_struct          (*dl_ph.pempty_struct)
#define pescape_u5             (*dl_ph.pescape_u5)
#define pfill_area3            (*dl_ph.pfill_area3)
#define pfill_area_set3_data   (*dl_ph.pfill_area_set3_data)
#define pgse_u4                (*dl_ph.pgse_u4)
#define pgse_u6                (*dl_ph.pgse_u6)
#define pinq_colr_facs         (*dl_ph.pinq_colr_facs)
#define pinq_disp_space_size3  (*dl_ph.pinq_disp_space_size3)
#define pinq_hlhsr_mode        (*dl_ph.pinq_hlhsr_mode)
#define pinq_hlhsr_mode_facs   (*dl_ph.pinq_hlhsr_mode_facs)
#define pinq_int_facs          (*dl_ph.pinq_int_facs)
#define pinq_light_source_facs (*dl_ph.pinq_light_source_facs)
#define pinq_num_disp_pris     (*dl_ph.pinq_num_disp_pris)
#define pinq_phigs_facs        (*dl_ph.pinq_phigs_facs)
#define pinq_sys_st            (*dl_ph.pinq_sys_st)
#define pinq_view_facs         (*dl_ph.pinq_view_facs)
#define pinq_ws_cat            (*dl_ph.pinq_ws_cat)
#define pinq_ws_st             (*dl_ph.pinq_ws_st)
#define popen_phigs            (*dl_ph.popen_phigs)
#define popen_struct           (*dl_ph.popen_struct)
#define popen_ws               (*dl_ph.popen_ws)
#define ppolyline_set3_colr    (*dl_ph.ppolyline_set3_colr)
#define ppost_struct           (*dl_ph.ppost_struct)
#define predraw_all_structs    (*dl_ph.predraw_all_structs)
#define pset_disp_upd_st       (*dl_ph.pset_disp_upd_st)
#define pset_hlhsr_id          (*dl_ph.pset_hlhsr_id)
#define pset_hlhsr_mode        (*dl_ph.pset_hlhsr_mode)
#define pset_int_colr          (*dl_ph.pset_int_colr)
#define pset_int_shad_method   (*dl_ph.pset_int_shad_method)
#define pset_int_style         (*dl_ph.pset_int_style)
#define pset_int_style_ind     (*dl_ph.pset_int_style_ind)
#define pset_line_colr         (*dl_ph.pset_line_colr)
#define pset_linetype          (*dl_ph.pset_linetype)
#define pset_linewidth         (*dl_ph.pset_linewidth)
#define pset_view_ind          (*dl_ph.pset_view_ind)
#define pset_view_rep3         (*dl_ph.pset_view_rep3)
#define pset_ws_win3           (*dl_ph.pset_ws_win3)
#define punpost_struct         (*dl_ph.punpost_struct)

#else /* F: the list */

F(void, pclose_phigs, (void))
F(void, pclose_struct, (void))
F(void, pclose_ws, (Pint))
F(void, pdel_struct, (Pint))
F(void, pempty_struct, (Pint))
F(void, pescape_u5, (const Pint *, const Pint *, void *))
F(void, pfill_area3, (const Ppoint_list3 *))
F(void, pfill_area_set3_data, (Pint, const Pfacet *, const Pedge_flag_set *,
                               const Pvertex3_set *))
F(void, pgse_u4, (Pflag))
F(void, pgse_u6, (Pfloat))
F(void, pinq_colr_facs, (Pint, Pint *, Pcolr_facs *))
F(void, pinq_disp_space_size3, (Pint, Pint *, Pdisp_space_size3 *))
F(void, pinq_hlhsr_mode, (Pint, Pint *, Pupd_st *, Pint *, Pint *))
F(void, pinq_hlhsr_mode_facs, (Pint, Pint, Pint, Pint *, Pint_list *, Pint *))
F(void, pinq_int_facs, (Pint, Pint, Pint, Pint *, Pint_facs *, Pint *))
F(void, pinq_light_source_facs, (Pint, Pint, Pint, Pint *, Pint_list *,
                                 Pint *, Pint *, Pint *))
F(void, pinq_num_disp_pris, (Pint, Pint *, Pint *))
F(void, pinq_phigs_facs, (Pint, Pint, Pint *, Pint *, Pint *, Pint *,
                          Pint_list *, Pint *, Pint *, Pint *))
F(void, pinq_sys_st, (Psys_st *))
F(void, pinq_view_facs, (Pint, Pint *, Pint *))
F(void, pinq_ws_cat, (Pint, Pint *, Pws_cat *))
F(void, pinq_ws_st, (Pws_st *))
F(void, popen_phigs, (const char *, size_t))
F(void, popen_struct, (Pint))
F(void, popen_ws, (Pint, const void *, Pint))
F(void, ppolyline_set3_colr, (Pint, const Pvertex3_set *))
F(void, ppost_struct, (Pint, Pint, Pfloat))
F(void, predraw_all_structs, (Pint, Pctrl_flag))
F(void, pset_disp_upd_st, (Pint, Pdefer_mode, Pmod_mode))
F(void, pset_hlhsr_id, (Pint))
F(void, pset_hlhsr_mode, (Pint, Pint))
F(void, pset_int_colr, (const Pgcolr *))
F(void, pset_int_shad_method, (Pint))
F(void, pset_int_style, (Pint_style))
F(void, pset_int_style_ind, (Pint))
F(void, pset_line_colr, (const Pgcolr *))
F(void, pset_linetype, (Pint))
F(void, pset_linewidth, (Pfloat))
F(void, pset_view_ind, (Pint))
F(void, pset_view_rep3, (Pint, Pint, const Pview_rep3 *))
F(void, pset_ws_win3, (Pint, const Plimit3 *))
F(void, punpost_struct, (Pint, Pint))

#endif /* F */
