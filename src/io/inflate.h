/*
 * inflate.h - DEFLATE data (RFC 1951) back into bytes: what a ZIP
 * member holds, and so a 3MF file from another program.  No X.
 */
#ifndef ED_INFLATE_H
#define ED_INFLATE_H

#include "port/ed_port.h"

/* The n bytes at src into dst (room for cap).  Returns the bytes
   written, or -1: damaged data, or more than cap. */
long ed_inflate(const ed_u8 *src, size_t n, ed_u8 *dst, size_t cap);

#endif
