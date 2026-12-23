/*
 * dl.c - shared libraries loaded at run time (see ed_port.h): the 3D
 * libraries (OpenGL, PEX, PHIGS, IRIS GL), so that the program starts
 * on a machine that has none of them.  Built with ED_DL; without it the
 * call says no.
 *
 * HP-UX on PA-RISC, 32-bit: shl_load() (9.x and 10.20 have no
 * dlopen()).  Each library goes to the HEAD of the search order
 * (BIND_FIRST), as one that was linked before the X library: HP's
 * libX11 calls functions that PEX and libXhp11 define again
 * (_hppex_ctl_PreInitialize, at XOpenDisplay), and theirs must be the
 * ones found.  So a list names the libraries last-linked first, and is
 * loaded before the display is opened (ED_DL_EARLY).
 * Elsewhere dlopen(); on AIX a name like "libGL.a(shr.o)" is a member
 * of an archive.
 *
 * A library is never unloaded: one that began to load others, or that
 * the X library knows by now, does not always come out whole.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "port/ed_port.h"

#define MAXNAME 256

/* the next name of a list entry ("a|b|c") into name; NULL at its end */
static const char *next_name(const char *p, char *name)
{
    const char *q;
    size_t len;

    if (*p == '\0')
        return NULL;
    q = strchr(p, '|');
    len = q != NULL ? (size_t)(q - p) : strlen(p);
    if (len >= MAXNAME)
        len = MAXNAME - 1;
    memcpy(name, p, len);
    name[len] = '\0';
    p += q != NULL ? (size_t)(q - p) : strlen(p);
    return *p == '|' ? p + 1 : p;
}

int ed_dl_there(const char *const *libs)
{
    char name[MAXNAME];
    const char *p;
    int i, any;

    for (i = 0; libs[i] != NULL; i++) {
        if (libs[i][0] == '?')
            continue;
        for (any = 0, p = libs[i]; !any &&
             (p = next_name(p, name)) != NULL; )
            any = name[0] != '/' || access(name, R_OK) == 0;
        if (!any)
            return 0;
    }
    return 1;
}

#ifndef ED_DL

int ed_dl_bind(const char *const *libs, const char *const *names,
               const size_t *offs, void *tab, char *why, size_t n)
{
    ED_UNUSED(libs);
    ED_UNUSED(names);
    ED_UNUSED(offs);
    ED_UNUSED(tab);
    ed_strlcpy(why, "built without run-time loading", n);
    return 0;
}

#else /* ED_DL */

#include <errno.h>

#define MAXLIB  8               /* libraries of one call */

#if defined(__hpux) && !defined(__LP64__) && !defined(__ia64)

#include <dl.h>

typedef shl_t lib_t;

static int lib_open(const char *name, lib_t *h, char *why, size_t n)
{
    errno = 0;
    *h = shl_load((char *)name, BIND_DEFERRED | BIND_FIRST, 0L);
    if (*h != NULL)
        return 1;
    ed_snprintf(why, n, "%s: %s", name,
                errno != 0 ? strerror(errno) : "can't load it");
    return 0;
}

static int lib_sym(lib_t h, const char *name, int data, void **p)
{
    *p = NULL;
    return shl_findsym(&h, (char *)name, data ? TYPE_DATA : TYPE_PROCEDURE,
                       (void *)p) == 0 && *p != NULL;
}

#else /* dlopen() */

#include <dlfcn.h>

#ifndef RTLD_GLOBAL
#define RTLD_GLOBAL 0
#endif

typedef void *lib_t;

static int lib_open(const char *name, lib_t *h, char *why, size_t n)
{
    const char *e;
    int mode = RTLD_LAZY | RTLD_GLOBAL;

#ifdef RTLD_MEMBER
    if (strchr(name, '(') != NULL)
        mode |= RTLD_MEMBER;
#endif
    *h = dlopen(name, mode);
    if (*h != NULL)
        return 1;
    e = dlerror();
    /* (most systems name the file in what they say) */
    if (e != NULL && strstr(e, name) != NULL)
        ed_strlcpy(why, e, n);
    else
        ed_snprintf(why, n, "%s: %s", name, e != NULL ? e : "can't load it");
    return 0;
}

static int lib_sym(lib_t h, const char *name, int data, void **p)
{
    ED_UNUSED(data);
    *p = dlsym(h, name);
    return *p != NULL;
}

#endif

/* One entry of the list: the first of its names that loads. */
static int open_any(const char *names, lib_t *h, char *why, size_t n)
{
    char name[MAXNAME], first[MAXNAME + 128];
    const char *p = names;

    first[0] = '\0';
    while ((p = next_name(p, name)) != NULL) {
        if (lib_open(name, h, why, n))
            return 1;
        if (first[0] == '\0')
            ed_strlcpy(first, why, sizeof first);
    }
    ed_strlcpy(why, first[0] != '\0' ? first : "no library named", n);
    return 0;
}

int ed_dl_bind(const char *const *libs, const char *const *names,
               const size_t *offs, void *tab, char *why, size_t n)
{
    lib_t h[MAXLIB];
    const char *name;
    void *p;
    int nh = 0, i, k, opt, data;

    if (sizeof(void *) != sizeof(void (*)(void))) {
        ed_strlcpy(why, "no run-time loading on this machine", n);
        return 0;
    }
    if (getenv("ETCHDOWN_NODL") != NULL) {      /* (a test) */
        ed_strlcpy(why, "ETCHDOWN_NODL is set", n);
        return 0;
    }
    for (i = 0; libs[i] != NULL && nh < MAXLIB; i++) {
        opt = libs[i][0] == '?';
        if (open_any(libs[i] + opt, &h[nh], why, n))
            nh++;
        else if (!opt)
            return 0;
    }
    for (i = 0; names[i] != NULL; i++) {
        data = names[i][0] == '=';
        name = names[i] + data;
        p = NULL;
        for (k = 0; k < nh && !lib_sym(h[k], name, data, &p); k++)
            ;
        if (k == nh) {
            ed_snprintf(why, n, "no %s%s in the library", name,
                        data ? "" : "()");
            return 0;
        }
        /* (a pointer of the function's own type is there, or one to
           the variable) */
        memcpy((char *)tab + offs[i], &p, sizeof p);
    }
    if (n > 0)
        why[0] = '\0';
    return 1;
}

#endif /* ED_DL */
