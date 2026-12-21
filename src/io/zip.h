/*
 * zip.h - a ZIP archive writer, store only (no compression): what a
 * 3MF package needs (ARCHITECTURE 9.2).  CRC-32 by table.  Every file
 * has the same date (1980-01-01), so the same input gives the same
 * bytes.  And a reader, for the members of another program's archive.
 * No X.
 */
#ifndef ED_ZIP_H
#define ED_ZIP_H

#include "port/ed_port.h"

typedef struct {
    ed_sbuf *out;       /* the archive */
    ed_sbuf  cd;        /* the central directory, as files are added */
    int      n;         /* files */
} ed_zip;

void   ed_zip_begin(ed_zip *z, ed_sbuf *out);
void   ed_zip_add(ed_zip *z, const char *name, const void *data, size_t n);
void   ed_zip_end(ed_zip *z);  /* the central directory and end record */

ed_u32 ed_crc32(const void *p, size_t n);

/* Reading (a 3MF file from another program): member `name` of the n
   bytes of a ZIP archive, stored or deflated, into *out (allocated:
   ed_free it; a 0 byte follows the data) and *len.  Names compare
   without case and without a first '/'.  0: the reason in err. */
int    ed_zip_get(const void *zip, size_t n, const char *name, char **out,
                  size_t *len, char *err, size_t esz);
/* Member number i's name into buf; 0 past the last one. */
int    ed_zip_name(const void *zip, size_t n, int i, char *buf, size_t bsz);

#endif
