/*
 * ed_port.h - the portability layer: everything that is missing, broken
 * or different on some target lives behind these functions.
 */
#ifndef ED_PORT_H
#define ED_PORT_H

#include <stdarg.h>
#include "port/ed_types.h"

#define ED_VERSION "0.0.14"

/* The SGI logo demo scene (demoscn.c, Debug > Scenes) is in IRIX builds
   only.  cc -DED_SGI_LOGO puts it in another build, to test it. */
#if (defined(__sgi) || defined(sgi)) && !defined(ED_SGI_LOGO)
#define ED_SGI_LOGO 1
#endif

/*
 * snprintf.c - C99 semantics on every target (HP-UX 9 has no snprintf):
 * output is always NUL-terminated when size > 0, and the return value is
 * the length the complete output would have had.
 * Supported: %d %i %u %x %X %o %c %s %f %e %E %g %G %p %%, flags
 * "-+ #0", width and precision (also "*"), and the l modifier.
 * Numeric widths are capped at 200 and precisions at 60.
 */
int ed_snprintf(char *buf, size_t size, const char *fmt, ...);
int ed_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);

/* str.c */
char  *ed_strdup(const char *s);
int    ed_strcasecmp(const char *a, const char *b);
size_t ed_strlcpy(char *dst, const char *src, size_t size);

/* file.c - whole files.  Errors: 0, and "name: reason" in err (esz
   bytes; err may be NULL).  ed_file_read NUL-terminates the data (not
   counted in *len); free it with ed_free.  ed_file_write writes a
   temporary file next to path, then renames it over path.
   ed_name_max: the longest file name path's directory takes (14 on old
   file systems), -1 if unknown. */
int         ed_file_read(const char *path, char **data, size_t *len,
                         char *err, size_t esz);
int         ed_file_write(const char *path, const void *data, size_t len,
                          char *err, size_t esz);
int         ed_file_exists(const char *path);
long        ed_name_max(const char *path);
const char *ed_basename(const char *path);
/* Folders and processes, for the autosave: ed_dir_make makes path
   (mode 700) unless it is there (1: a folder now); ed_dir_scan calls fn
   with each name in dir (0: can't read it); ed_file_mtime: seconds since
   1970, -1 none; ed_pid_alive: the process runs (perhaps as another
   user). */
int         ed_dir_make(const char *path);
int         ed_dir_scan(const char *dir,
                        void (*fn)(void *ctx, const char *name), void *ctx);
long        ed_file_mtime(const char *path);
long        ed_pid(void);
int         ed_pid_alive(long pid);

/* endian.c - byte helpers.  Never fwrite() a struct. */
void   ed_put_u16le(ed_u8 *p, ed_u16 v);
void   ed_put_u32le(ed_u8 *p, ed_u32 v);
void   ed_put_f32le(ed_u8 *p, ed_f32 v);
void   ed_put_u32be(ed_u8 *p, ed_u32 v);
ed_u16 ed_get_u16le(const ed_u8 *p);
ed_u32 ed_get_u32le(const ed_u8 *p);
ed_f32 ed_get_f32le(const ed_u8 *p);
ed_u32 ed_get_u32be(const ed_u8 *p);
int    ed_host_big_endian(void);

/* mem.c - allocation never returns NULL; it exits with a message. */
void *ed_malloc(size_t n);
void *ed_calloc(size_t n, size_t size);
void *ed_realloc(void *p, size_t n);
void  ed_free(void *p);

/* mem.c - diagnostics to stderr, prefixed "etchdown: ". */
void ed_warn(const char *fmt, ...);
void ed_die(const char *fmt, ...);

/* time.c - wall-clock milliseconds from an arbitrary origin. */
double ed_time_ms(void);

/* dl.c - shared libraries loaded at run time (cc -DED_DL): the 3D
   libraries.  ed_dl_bind loads the libraries of libs (a NULL ends the
   list; in one string, names with '|' between them are tried in turn
   and the first that loads is taken; after a '?' the library may be
   missing), finds each function of names in them (a NULL ends the list;
   after a '=' the name is a variable's) and puts its address at its
   place of offs in the table tab: a struct of pointers.  0: it can't,
   and why (n bytes) says why. */
int ed_dl_bind(const char *const *libs, const char *const *names,
               const size_t *offs, void *tab, char *why, size_t n);
/* 1: the libraries of libs are there, as files (a name that is not a
   path counts as there; so does one after a '?') */
int ed_dl_there(const char *const *libs);
/* HP-UX: a 3D library must be loaded before the program opens the
   display, and only one driver's a process (dl.c): the drivers load
   theirs only when told to (ed_px_load ...), never at their first use */
#if defined(ED_DL) && (defined(__hpux) || defined(ED_DL_TEST_EARLY))
#define ED_DL_EARLY 1
#endif

/* sbuf.c - a growable, always NUL-terminated string. */
typedef struct {
    char   *s;          /* "" after init, never NULL */
    size_t  n, cap;     /* length without the NUL; allocated bytes */
} ed_sbuf;

void ed_sb_init(ed_sbuf *b);
void ed_sb_free(ed_sbuf *b);
void ed_sb_clear(ed_sbuf *b);
void ed_sb_add(ed_sbuf *b, const char *s);
void ed_sb_printf(ed_sbuf *b, const char *fmt, ...);
void ed_sb_mem(ed_sbuf *b, const void *p, size_t n);   /* any bytes */
/* The words of s (blanks between them), as many to a line as fit in
   width columns, each line after indent; "(none)" for none. */
void ed_sb_words(ed_sbuf *b, const char *s, const char *indent, int width);

#endif
